/* SPDX-License-Identifier: GPL-2.0-or-later */
/* rdculavt.c - RDCULAP.386's clock for short waits: channel 0 of the timer chip, which
   Windows' timer driver owns, only read, by the read-back command (design record 0060,
   section 5). Written new in rdc-usb-dos.

   Its divisor is whatever Windows has set and may change. So a reload between two readings
   counts what was left before it and no more: a wait is never shorter than asked, and longer
   by no more than the time between two readings at each reload. */
#include "vxd.h"
#include "rdculav.h"

#define STILL 60000UL           /* readings of one count: the channel stands */

static u32 sum, last;
static int stands = 1;

static u32 sample(int *half)
{
    u32 flags = irq_save(), status, count;

    outb(0x43, 0xC2);
    status = inb(0x40);
    count = inb(0x40);
    count |= (u32)inb(0x40) << 8;
    irq_restore(flags);
    *half = (status & 6) == 6;          /* mode 3 counts by two */
    return count ? count : 0x10000UL;
}

/* Input clocks, 1193 a millisecond; the differences alone mean anything. */
u32 lap_clock(void)
{
    int half;
    u32 count = sample(&half), step = count <= last ? last - count : last;

    last = count;
    sum += half ? (step + 1) >> 1 : step;
    return sum;
}

int lap_clock_init(void)
{
    u32 n, first = lap_clock();

    for (n = 0; n < STILL; ++n)
        if (lap_clock() - first >= 100) {
            stands = 0;
            return 1;
        }
    return 0;
}

/* At least us microseconds, up to 3 seconds. */
void lap_stall(u32 us)
{
    u32 clocks = (us * 1222UL >> 10) + 1, start, now, seen, still = 0;

    if (!stands) {
        start = seen = lap_clock();
        while ((now = lap_clock()) - start < clocks) {
            if (now != seen) still = 0;
            else if (++still == STILL) {
                stands = 1;
                break;
            }
            seen = now;
        }
        if (!stands) return;
    }
    while (us--) inb(0x80);     /* a port read is a microsecond or less: the last resort */
}
