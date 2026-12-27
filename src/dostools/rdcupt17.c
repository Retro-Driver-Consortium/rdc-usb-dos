/* INT 17h timing in bare DOS, design record 0016, section 14.6. */
#include <dos.h>
#include <i86.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rdcutclk.h"

#define DAY_TICKS 0x1800b0UL

static void (__interrupt __far *previous)(void);
static unsigned scenario;

static unsigned resident_end(void);
#pragma aux resident_end = "mov ax,sp" "shr ax,1" "shr ax,1" "shr ax,1" \
    "shr ax,1" "mov dx,ss" "add ax,dx" value [ax] modify exact [ax dx]

static void __interrupt __far printer_hook(union INTPACK r)
{
    unsigned start, polls = 0xffff;

    if (r.w.dx == 0 && r.w.ax == HOOK_QUERY) {
        r.w.ax = HOOK_ANSWER;
        return;
    }
    if (r.w.dx == 0 && (r.w.ax & ~3U) == HOOK_MODE) {
        scenario = r.w.ax & 3;
        r.w.ax = HOOK_ANSWER;
        return;
    }
    if (r.w.dx == 0 && r.h.ah <= 2 && scenario != NATIVE) {
        if (scenario == BUSY) {
            r.h.ah = 0x10;
            return;
        }
        if (scenario == TIMEOUT) {
            r.h.ah = 0x11;
            return;
        }
        start = pit2_read();
        while ((unsigned)(start - pit2_read()) < HOOK_DELAY && --polls)
            ;
    }
    _chain_intr(previous);
}

struct stamp {
    unsigned long epoch;
    unsigned phase;
};

static int stamp(struct stamp *s)
{
    unsigned flags, status, low, count, first, last;
    volatile unsigned long __far *ticks = MK_FP(0x40, 0x6c);

    flags = clock_lock();
    outp(0x20, 0x0a);
    do {
        first = inp(0x20) & 1;
        outp(0x43, 0xc2);
        status = inp(0x40);
        low = inp(0x40);
        count = low | (inp(0x40) << 8);
        last = inp(0x20) & 1;
    } while (first != last);
    s->epoch = *ticks + last;
    clock_unlock(flags);
    if ((status & 0x7f) == 0x36)
        s->phase = (unsigned)(0 - count) / 2 + ((status & 0x80) ? 0 : 32768U);
    else if ((status & 0x7f) == 0x34)
        s->phase = 0 - count;
    else
        return 0;
    if (s->epoch == DAY_TICKS)
        s->epoch = 0;
    return 1;
}

int main(int argc, char **argv)
{
    static const char *const names[] = {"native", "busy-sim", "timeout-sim", "chain"};
    unsigned keep = argc == 2 && !stricmp(argv[1], "/KEEP");
    unsigned fn, i, status, saved, env, paragraphs;
    unsigned long elapsed;
    struct stamp a, b;
    struct timing stats;
    FILE *out;

    if (argc > 2 || (argc == 2 && !keep))
        return 1;
    if (printer_call(HOOK_QUERY) == HOOK_ANSWER)
        return 1;
    out = fopen("C:\\RDCU\\PT17.TXT", "w");
    if (!out)
        return 1;
    saved = pit2_start();
    previous = _dos_getvect(0x17);
    fputs("D 1\n", out);
    for (scenario = NATIVE; scenario <= CHAIN; ++scenario) {
        if (scenario == BUSY)
            _dos_setvect(0x17, (void (__interrupt __far *)(void))printer_hook);
        for (fn = 0; fn < 3; ++fn) {
            memset(&stats, 0, sizeof(stats));
            for (i = 0; i < SAMPLE_COUNT; ++i) {
                if (!stamp(&a))
                    goto fail;
                status = printer_call((fn << 8) | 'T') >> 8;
                if (!stamp(&b))
                    goto fail;
                if (b.epoch < a.epoch)
                    b.epoch += DAY_TICKS;
                elapsed = (b.epoch - a.epoch) * 65536UL + b.phase - a.phase;
                if (elapsed >= 0x80000000UL)
                    goto fail;
                status_add(&stats, elapsed, status);
            }
            fprintf(out, "I %s %u %lu %lu %lu %lu %lu %u %u %u %u\n",
                    names[scenario], fn, stats.n, stats.min, stats.max, stats.sum,
                    stats.sum / stats.n, stats.both, stats.either, stats.busy, stats.timeout);
        }
    }
    scenario = CHAIN;
    fputs("END\n", out);
    if (fclose(out))
        goto restore;
    if (keep) {
        env = *(unsigned __far *)MK_FP(_psp, 0x2c);
        if (env)
            _dos_freemem(env);
        /* Keep through the DOS stack segment used by the small-model link. */
        paragraphs = resident_end() - _psp + 16;
        env = *(unsigned __far *)MK_FP(_psp - 1, 3);
        _dos_keep(0, paragraphs < env ? paragraphs : env);
    }
    _dos_setvect(0x17, previous);
    outp(0x61, (inp(0x61) & ~3) | saved);
    return 0;

fail:
    fclose(out);
restore:
    _dos_setvect(0x17, previous);
    outp(0x61, (inp(0x61) & ~3) | saved);
    return 1;
}
