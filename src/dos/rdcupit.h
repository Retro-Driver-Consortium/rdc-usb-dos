/* rdcupit.h - RDCUCORE.BIN: the PIT clock's interface (rdcupit.c).

   Written new in rdc-usb-dos (design record 0002, section 4.4); not from
   WINUSB. Included by the image's files and by the build host's model of the
   PIT and the PIC (tests/dos-host/pitmodel.c); u32 and s32 come from the
   includer. */
#ifndef RDCUPIT_H
#define RDCUPIT_H

#define RDCU_PIT_KHZ    1193UL  /* input clocks a millisecond, for the figures */

struct rdcu_pit_stats {
    u32 divisor;                /* D, as taken */
    u32 measured;               /* the largest count read while measuring */
    u32 mode;                   /* 2 or 3 */
    u32 readings;               /* readings of channel 0 */
    u32 joins;                  /* first readings of a call, Q joined from N, p and L */
    u32 phase_edges;            /* edges counted by the phase inside calls */
    u32 boundary;               /* edges that came during a reading */
    u32 lost;                   /* edges the PIC could not hold, in all (section 1's L) */
    u32 l_max;                  /* the most lost in one call */
    u32 early_edges;            /* edges counted at a first reading before N or p showed them */
    u32 owed_max;               /* the most edges counted and not yet shown */
    u32 unphased;               /* edges shown that the phase did not see inside a call */
    u32 shown_back;             /* N + p found lower than before */
    u32 held;                   /* readings that would have put T back */
    u32 mode_seen;              /* readings with another mode than measured */
    u32 above_d;                /* readings with a count above the divisor */
    u32 zero_skip;              /* counts of 0 at a call's first reading placed at 0 for want of history */
};
extern struct rdcu_pit_stats rdcu_pit;

u32 rdcu_pit_init(volatile u32 *irq0);  /* 0, or why the PIT clock is not used */
void rdcu_pit_enter(void);              /* a call's first reading */
void rdcu_pit_leave(void);              /* a call's last reading */
u32 rdcu_pit_clk(void);                 /* T's low half, input clocks */
u32 rdcu_pit_ms(void);                  /* T in milliseconds */
void rdcu_pit_stall(u32 us);            /* at least us microseconds */
u32 rdcu_pit_ok(void);
u32 rdcu_pit_edges(void);               /* Q, the edges counted since the epoch */

#endif
