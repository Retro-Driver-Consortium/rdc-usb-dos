/* Clock and answer fields shared by the COMM timing probes (record 0016). */
#ifndef RDCUTCLK_H
#define RDCUTCLK_H

#include <conio.h>

#define PIT_HZ 1193182UL
#define HOOK_DELAY 9546
#define HOOK_QUERY 0xfe17
#define HOOK_ANSWER 0x175a
#define HOOK_MODE 0xfe20
#define SAMPLE_COUNT 16

enum { NATIVE, BUSY, TIMEOUT, CHAIN };

static unsigned clock_lock(void);
static void clock_unlock(unsigned);
#pragma aux clock_lock = "pushf" "pop ax" "cli" value [ax] modify exact [ax]
#pragma aux clock_unlock = "push ax" "popf" parm [ax] modify exact []

static unsigned printer_call(unsigned);
#pragma aux printer_call = \
    "pushf" "push ds" "push es" "push bp" "push si" "push di" \
    "push bx" "push cx" "push dx" "xor dx,dx" "int 17h" \
    "pop dx" "pop cx" "pop bx" "pop di" "pop si" "pop bp" \
    "pop es" "pop ds" "popf" parm [ax] value [ax] modify exact [ax]

/* Channel 2 is reserved for this fixture. Preserve other port 61h bits. */
static unsigned pit2_start(void)
{
    unsigned flags = clock_lock();
    unsigned saved = inp(0x61);
    outp(0x61, saved & ~3);
    outp(0x43, 0xb4);
    outp(0x42, 0);
    outp(0x42, 0);
    outp(0x61, (saved & ~3) | 1);
    clock_unlock(flags);
    return saved & 3;
}

static unsigned pit2_read(void)
{
    unsigned lo;
    outp(0x43, 0x80);
    lo = inp(0x42);
    return lo | (inp(0x42) << 8);
}

struct timing {
    unsigned long n, min, max, sum, late40, late60;
    unsigned both, either, busy, timeout;
};

static void timing_add(struct timing *s, unsigned long ticks)
{
    if (!s->n || ticks < s->min)
        s->min = ticks;
    if (ticks > s->max)
        s->max = ticks;
    ++s->n;
    s->sum += ticks;
    if (ticks > PIT_HZ * 40 / 1000)
        ++s->late40;
    if (ticks > PIT_HZ * 60 / 1000)
        ++s->late60;
}

static void status_add(struct timing *s, unsigned long ticks, unsigned status)
{
    s->both = s->n ? s->both & status : status;
    s->either |= status;
    s->busy += !(status & 0x80);
    s->timeout += !!(status & 1);
    timing_add(s, ticks);
}

#endif
