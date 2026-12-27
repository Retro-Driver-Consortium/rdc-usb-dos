#ifdef RDCU_VXD_POISON
/* Test-only probe of reading E4, design record 0010, section 20.9 (task 7.9-R).
 * Built only into the poison images, outside out/. The entry calls it with the linked
 * BSS bounds: at System_Exit to fill the BSS with a pattern, and at the next start's
 * Sys_Critical_Init to count the pattern before the clear and again after it. Its own
 * state is file-backed data, which the loader writes from the file at each start; it
 * keeps nothing in BSS. */
#ifndef RDCU_POISON_HOST
#include "rdcvlib.h"
#include "rdcvcpu.h"
#endif

#define RDCU_POISON_WORD 0x5A504452UL   /* 'RDPZ' */
#define POISON_CLEAN 'N'
#define POISON_FILLED 'F'
#define POISON_SYSTEM_EXIT 5u

/* A second start reads POISON_CLEAN here unless the loader kept the first session's
 * initialized data as well; the probe reports that as stale. */
static volatile unsigned char poison_state = POISON_CLEAN;

/* The line's kind after the prefix the trace lines have. Split from poison_prefix so that
 * each fixed character is written once per function (scripts/check-keylog.py). */
static void poison_kind(char kind)
{
    outb(0xE9, 'D');
    outb(0xE9, ':');
    outb(0xE9, ' ');
    outb(0xE9, kind);
}

static void poison_prefix(char kind)
{
    outb(0xE9, 'R');
    outb(0xE9, 'D');
    outb(0xE9, 'C');
    outb(0xE9, 'U');
    outb(0xE9, 'V');
    outb(0xE9, 'X');
    poison_kind(kind);
}

static void poison_value(u32 value)
{
    static const char digits[] = "0123456789ABCDEF";
    unsigned int shift;

    outb(0xE9, ' ');
    for (shift = 32; shift; shift -= 4)
        outb(0xE9, digits[(value >> (shift - 4)) & 15]);
}

static void poison_end(void)
{
    outb(0xE9, 13);
    outb(0xE9, 10);
}

/* Called before the clear: the read of uninitialized data the normal images never make. */
u32 __cdecl rdcu_poison_count(const volatile u32 *first, const volatile u32 *end)
{
    u32 count = 0;

    while (first < end)
        if (*first++ == RDCU_POISON_WORD)
            ++count;
    return count;
}

/* The dwords that are not zero: what a clear of any width leaves behind. */
static u32 poison_left(const volatile u32 *first, const volatile u32 *end)
{
    u32 count = 0;

    while (first < end)
        if (*first++)
            ++count;
    return count;
}

/* Called after the clear: the pattern count before it, the count after it (zero when the
 * clear covered the whole BSS), the dwords cleared, 1 when the file-backed state still
 * said filled, and the dwords the clear did not make zero. */
void __cdecl rdcu_poison_probe(const volatile u32 *first, const volatile u32 *end, u32 before)
{
    u32 stale = poison_state == POISON_FILLED;

    poison_state = POISON_CLEAN;
    poison_prefix('Z');
    poison_value(before);
    poison_value(rdcu_poison_count(first, end));
    poison_value((u32)(end - first));
    poison_value(stale);
    poison_value(poison_left(first, end));
    poison_end();
}

/* Called after each dispatch: System_Exit leaves the pattern for the next start. */
void __cdecl rdcu_poison_fill(unsigned int message, volatile u32 *first, volatile u32 *end)
{
    volatile u32 *at = first;

    if (message != POISON_SYSTEM_EXIT)
        return;
    while (at < end)
        *at++ = RDCU_POISON_WORD;
    poison_state = POISON_FILLED;
    poison_prefix('F');
    poison_value((u32)(end - first));
    poison_end();
}

/* Called before each dispatch: once filled, no later message of the session reaches the
 * C dispatch, which would read the pattern as state. At Sys_Critical_Init the probe has
 * already reset the state, so a stale state cannot keep the next start from its dispatch. */
int __cdecl rdcu_poison_skip(void)
{
    return poison_state == POISON_FILLED;
}
#endif
