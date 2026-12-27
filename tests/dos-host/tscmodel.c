/* tscmodel.c - the counter path of src/dos/rdcuplat.c (calibrate, plat_ms,
   plat_udelay) run against a model of a time stamp counter, of PIT channels 0
   and 2 and of port 61h, on the build host.

   Written new in rdc-usb-dos (design record 0002, section 1, "The check before
   use": "The counter path is tested the same way over a model of a counter
   calibrated against the PIT, with a calibration error, a rate that changes
   and a counter that stops"; section 4.43; roadmap task 12.5); test code, not
   a driver of this project. Built for the build host with Open Watcom 2 and
   run by scripts\build.ps1 -Target src; a failure stops the build, and altered
   copies (tscalter.py) must each fail it.

   rdcucpu.h's ports and the counter are inline instructions, so this file
   stands in for it and for rdcutest.h (their guards defined here) and includes
   rdcuplat.c, with rdcuqdiv.c for rdcu_div64 and rdcu_muldiv, as the image has
   them.

   The model: time t in nanoseconds. The counter runs at f counts a second in
   segments: a segment may change the rate, stop the counter or set it to 0
   (a suspend). PIT input clock k is the floor of t x 1,193,182 / 10^9.
   Channel 0 runs from before the start in mode 2 or 3 at a divisor; channel 2
   is armed by the control word B0h, loaded at the first input clock after the
   second byte of its count and its output high at the count's N-th clock
   after that (the 8254's data sheet, mode 0: the output high N + 1 clocks
   after the count is written); port 61h bit 5 shows channel 2's output, or
   never shows it. Each port access takes 700 to 1,300 ns (a fixed
   pseudo-random sequence), a read of the counter 10 ns, a pause 20 ns. A stop
   of the processor (an SMI, an emulator's thread not run) adds its length to
   t at a stated time, the counter running on through it. A wait that runs
   past a stated bound of model time is ended by the model and recorded as
   held. */
#include <stdio.h>
#include <string.h>
#include <setjmp.h>
#include <stdlib.h>
#define RDCUCPU_H
#define RDCUTEST_H
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned long u32;
typedef unsigned long long u64;
typedef signed long s32;
#ifndef NULL
#define NULL ((void *)0)
#endif
#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))
#define OPT_COM1        0x0200u
#define OPT_SCREEN      0x00010000UL

static unsigned badport;
static u8 inb(u16 port);
static void outb(u16 port, u8 v);
static u32 rdtsc_lo(void);
static u64 rdtsc64(void);
static void cpu_pause(void);
static void reload_cr3(void) { }
static void rdcu_log(const char *s) { (void)s; }
static void rdcu_log_keep(char c) { (void)c; }
#include "rdcuqdiv.c"
#include "rdcuplat.c"

/* ---- the model ---- */
#define NS      1000000000ULL
#define PIT_HZ  1193182ULL

static u64 t;                   /* now, ns */
struct seg {
    u64 at;                     /* from this time */
    u64 base;                   /* the counter's value there */
    u32 f;                      /* counts a second; 0: stopped */
};
static struct seg segs[40];
static int nsegs;
static u64 stop_at[8], stop_len[8];
static int nstops, stops_done;
static int reading;             /* the calibration's readings begun (channel 2's count written) */
static u32 stop_in;             /* readings (bit n - 1 for reading n) with a 90 ms stop 5 ms in */
static u64 cstop_ns;            /* the counter stopped this long, 2 ms into every reading */
static u32 seq = 12345;
static int ch2_shows = 1;
static u32 D0 = 65536;          /* channel 0's divisor */
static int m3 = 1;              /* channel 0 in mode 3, else mode 2 */
static u64 ch0_off;             /* channel 0's place at t = 0, in input clocks */
static u8 s61;
static int ch2_armed, ch2_bytes;
static u32 ch2_n;
static u64 ch2_high;            /* the input clock its output is high from */
static int latched, lbyte, status_next;
static u32 lcount;
static u32 lprev;               /* the count latched before, and the reloads its rise showed */
static unsigned reloads;
static u64 c0stop_ns;           /* a stop of the processor this long in channel 0's loop, */
static int c0stop_after;        /* at the first count read within 40 clocks before a reload, or after it, */
static int c0stop_every;        /* once in the calibration or once in every reading */
static int c0stop_done, c0stops;
static int c0first;             /* the stop at the loop's first read instead, ending a few clocks
                                   before the reload that follows */
static int wstop;               /* a 90 ms stop right after channel 2's count is written: 1 in the
                                   first reading, 2 in every reading */
static u8 lstatus;
static u64 guard = ~0ULL;       /* a wait past this time is ended */
static int held;
static double low_part;         /* the calibration's low error, a part: real time short by it */
static double high_part;        /* its high error, a part: real time long by it */
static jmp_buf hold_jb;

static u32 rnd(void)
{
    seq = seq * 1103515245UL + 12345UL;
    return (seq >> 16) & 0x7FFF;
}

static u64 scale(u64 dt, u64 per_s, u64 unit)
{
    return (dt / unit) * per_s + (dt % unit) * per_s / unit;
}

static u64 tsc_at(u64 when)
{
    int i = nsegs - 1;
    while (i > 0 && segs[i].at > when) i--;
    return segs[i].base + scale(when - segs[i].at, segs[i].f, NS);
}

static u64 pclk(void)
{
    return scale(t, PIT_HZ, NS) + ch0_off;
}

/* a segment from a time at or after the last one's: the rate f (0: the
   counter stopped), the counter's value carried on or, with reset, 0 */
static void add_seg(u64 at, u32 f, int reset)
{
    struct seg *s;
    if (nsegs >= (int)ARRAY_SIZE(segs)) return;
    s = &segs[nsegs];
    s->base = reset ? 0 : tsc_at(at);
    s->at = at;
    s->f = f;
    nsegs++;
}

/* time goes on; a stop of the processor falls inside it */
static void adv(u64 ns)
{
    t += ns;
    while (stops_done < nstops && t >= stop_at[stops_done]) {
        t += stop_len[stops_done];
        stops_done++;
    }
    if (t > guard) {
        held = 1;
        longjmp(hold_jb, 1);
    }
}

static void access(void)
{
    adv(700 + rnd() % 601);
}

/* channel 0's count at input clock k (mode 2: D down to 1; mode 3, an even
   divisor: D down by two in each half), and its output */
static u32 ch0_count(u64 k, int *out)
{
    u64 p = k % D0;
    if (!m3) {
        *out = p != D0 - 1;
        return D0 - (u32)p;
    }
    *out = p < D0 / 2;
    return D0 - 2 * (u32)(p % (D0 / 2));
}

static u8 inb(u16 port)
{
    u8 v;
    access();
    switch (port) {
    case 0x61:
        v = (u8)(s61 & 0x03);
        if (ch2_shows && ch2_armed && ch2_bytes == 2 && (s61 & 1) && pclk() >= ch2_high) v |= 0x20;
        return v;
    case 0x40:
        if (status_next) {
            status_next = 0;
            return lstatus;
        }
        if (!latched) break;
        if (lbyte++ == 0) return (u8)lcount;
        latched = 0;
        return (u8)(lcount >> 8);
    }
    badport++;
    return 0xFF;
}

static void outb(u16 port, u8 v)
{
    int out;
    access();
    switch (port) {
    case 0x61:
        s61 = v;
        return;
    case 0x43:
        if (v == 0xB0) {
            ch2_armed = 1;
            ch2_bytes = 0;
            return;
        }
        if (v == 0x00) {
            if (!latched) {
                lcount = ch0_count(pclk(), &out) & 0xFFFF;
                if ((lcount ? lcount : 65536UL) > (lprev ? lprev : 65536UL)) reloads++;
                lprev = lcount;
                if (c0first && !c0stop_done && nstops < (int)ARRAY_SIZE(stop_at)) {
                    u32 cnt = lcount ? lcount : 65536UL;
                    u32 left = m3 ? cnt / 2 : cnt;      /* clocks to the reload */
                    if (left > 8) {
                        stop_at[nstops] = t;
                        stop_len[nstops++] = scale(left - 5, NS, PIT_HZ);
                        c0stops++;
                    }
                    c0stop_done = 1;
                }
                if (c0stop_ns && !c0stop_done && nstops < (int)ARRAY_SIZE(stop_at)) {
                    u32 cnt = lcount ? lcount : 65536UL;
                    u32 win = m3 ? 80 : 40;
                    if (c0stop_after ? cnt + win > D0 : cnt <= win + (m3 ? 2 : 1)) {
                        stop_at[nstops] = t;
                        stop_len[nstops++] = c0stop_ns;
                        c0stop_done = 1;
                        c0stops++;
                    }
                }
                latched = 1;
                lbyte = 0;
            }
            return;
        }
        if (v == 0xE2) {
            (void)ch0_count(pclk(), &out);
            lstatus = (u8)((out ? 0x80 : 0) | 0x30 | ((m3 ? 3 : 2) << 1));
            status_next = 1;
            return;
        }
        break;
    case 0x42:
        if (!ch2_armed || ch2_bytes >= 2) break;
        if (ch2_bytes++ == 0) {
            ch2_n = v;
        } else {
            ch2_n |= (u32)v << 8;
            ch2_high = pclk() + 1 + ch2_n;
            reading++;
            if (c0stop_every || c0first == 2) c0stop_done = 0;
            if ((wstop == 1 && reading == 1) || wstop == 2) {
                stop_at[nstops % ARRAY_SIZE(stop_at)] = t;
                stop_len[nstops % ARRAY_SIZE(stop_at)] = 90000000ULL;
                if (nstops < (int)ARRAY_SIZE(stop_at)) nstops++;
            }
            if ((stop_in >> (reading - 1)) & 1 && nstops < (int)ARRAY_SIZE(stop_at)) {
                stop_at[nstops] = t + 5000000ULL;
                stop_len[nstops++] = 90000000ULL;
            }
            if (cstop_ns) {
                add_seg(t + 2000000ULL, 0, 0);
                add_seg(t + 2000000ULL + cstop_ns, segs[0].f, 0);
            }
        }
        return;
    }
    badport++;
}

static u32 rdtsc_lo(void)
{
    adv(10);
    return (u32)tsc_at(t);
}

static u64 rdtsc64(void)
{
    adv(10);
    return tsc_at(t);
}

static void cpu_pause(void)
{
    adv(20);
}

/* ---- the cases ---- */
static unsigned checks, failures;
static char cname[160];
/* With TSCMODEL_FIRST_FAIL set in the environment (tscalter.py sets it for its altered
   copies) the run ends at the first failure: an altered copy need only fail once, and
   one run to the end takes as long as the whole model, many times that where the
   alteration makes the calibration take its most readings */
static int first_fail;

static void check(int ok, const char *what)
{
    checks++;
    if (!ok) {
        failures++;
        printf("tscmodel: FAIL %s: %s (tsc_per_ms %lu)\n", cname, what, tsc_per_ms);
        if (first_fail) {
            printf("tscmodel: stopped at the first failure, check %u\n", checks);
            fflush(stdout);
            exit(1);
        }
    }
}

/* a fresh machine: a counter at f from t = 0 */
static void fresh(const char *name, u32 f)
{
    strncpy(cname, name, sizeof(cname) - 1);
    t = 1000000ULL + rnd() * 1000ULL;
    nsegs = 1;
    segs[0].at = 0;
    segs[0].base = 0x12345678ULL * (rnd() + 1);
    segs[0].f = f;
    nstops = stops_done = 0;
    reading = 0;
    stop_in = 0;
    cstop_ns = 0;
    ch2_shows = 1;
    D0 = 65536;
    m3 = 1;
    ch0_off = rnd() * 7ULL;
    s61 = 0x30;
    ch2_armed = ch2_bytes = 0;
    latched = status_next = 0;
    lprev = 0;
    reloads = 0;
    c0stop_ns = 0;
    c0stop_after = c0stop_every = c0stop_done = c0stops = 0;
    wstop = 0;
    c0first = 0;
    guard = ~0ULL;
    held = 0;
    badport = 0;
    tsc_per_ms = tsc_per_us = 0;
    low_part = high_part = 0;
}

/* from now on another rate (0 stops it), the counter's value kept or, with
   reset, set to 0 */
static void set_rate(u32 f, int reset)
{
    add_seg(t, f, reset);
}

/* the calibration's error in parts per million, against the rate at INIT */
static long cal_ppm(u32 f)
{
    double e = ((double)tsc_per_ms * 1000.0 - (double)f) / (double)f;
    return (long)(e * 1e6 + (e < 0 ? -0.5 : 0.5));
}

static long worst[2][2] = { { 1000000L, -1000000L }, { 1000000L, -1000000L } };

/* the calibration within its stated bounds. By channel 2: never more than 1
   count a millisecond low (the truncation of lo / 10), and at most 400 ppm
   high (the one-shot's N + 1 clocks, the last read of port 61h and the
   counter's reads, each of them lengthening the reading). By channel 0: never
   more than 1,000 ppm low and at most 5,000 ppm high (its count read every
   three port accesses, a reading's start and end each placed within the
   clocks between two reads, and the part after each reload lost) */
static void check_cal(u32 f)
{
    long ppm = cal_ppm(f);
    int p = !ch2_shows;
    if (ppm < worst[p][0]) worst[p][0] = ppm;
    if (ppm > worst[p][1]) worst[p][1] = ppm;
    low_part = ppm < 0 ? -ppm / 1e6 : 0;
    high_part = ppm > 0 ? ppm / 1e6 : 0;
    if (p) {
        check(ppm >= -1000 && ppm <= 5000, "the calibration by channel 0 more than 1,000 ppm low or 5,000 ppm high");
    } else {
        check(tsc_per_ms + 1 >= f / 1000, "the calibration more than a count a millisecond low");
        check(ppm <= 400, "the calibration more than 400 ppm high");
    }
    check(badport == 0, "a port the model does not know");
}

/* ent_init's lines for the counter path (rdcutest.c) */
static void init_entry(u32 ms0)
{
    calibrate();
    tsc_base = rdtsc64();
    ms_base = ms0;
}

/* plat_ms is the counter's counts since the base over tsc_per_ms, taken
   modulo 2^32 as WINUSB's quotient cast to 32 bits (platdos.c 116) */
static u32 expect_ms(void)
{
    u64 d = tsc_at(t) - tsc_base;
    u64 q = d / tsc_per_ms;
    return ms_base + (u32)(q & 0xFFFFFFFFULL);
}

/* time on to the counter's count of q milliseconds since the base, at the
   calibrated rate, and a few counts past it */
static void adv_to_ms(u64 q)
{
    u64 want = q * tsc_per_ms + 16, have = tsc_at(t) - tsc_base;
    if (want > have) adv(scale(want - have, NS, segs[nsegs - 1].f) + 1);
}

static void check_ms(const char *what)
{
    u32 got = plat_ms();        /* its read of the counter is 10 ns before t */
    u32 want = expect_ms();
    char m[160];
    sprintf(m, "%s: plat_ms %lu, the counter says %lu", what, got, want);
    check(got == want || got + 1 == want, m);
}

/* plat_udelay(us): at least us by the counter as calibrated, at least us of
   real time less the calibration's low error, and at most us plus 0.05 per
   cent and 2 us; returns the real time it took, ns */
static u64 udelay_case(u32 us, int strict)
{
    u64 t0 = t, c0 = tsc_at(t), dt, dc;
    char m[160];
    plat_udelay(us);
    dt = t - t0;
    dc = tsc_at(t) - c0;
    if (strict) {
        sprintf(m, "plat_udelay(%lu): %lu counts, %lu ns", us, (u32)dc, (u32)dt);
        check((double)dc >= (double)us * (double)tsc_per_ms / 1000.0, m);
        check((double)dt >= (double)us * 1000.0 * (1.0 - 1.0 / (double)tsc_per_ms - low_part) - 20.0, m);
        check((double)dt <= (double)us * 1000.0 * (1.0005 + high_part) + 2000.0, m);
    }
    return dt;
}

static const u32 rates[] = {
    59904000UL, 60000000UL, 66666666UL, 75000000UL, 90000000UL, 99999999UL,
    133333333UL, 166000000UL, 200000000UL, 233000000UL, 333333333UL,
    450000000UL, 999000000UL, 1000000000UL, 2400000000UL, 3999999999UL
};
static const u32 waits[] = { 1, 2, 5, 10, 20, 50, 100, 500, 1000, 2000, 10000, 50000, 100000, 1000000 };

int main(void)
{
    unsigned i, j, r;
    u32 ms0, a, b;
    char nm[160];
    long lo_reads;

    first_fail = getenv("TSCMODEL_FIRST_FAIL") != NULL;
    /* 1. the calibration at each rate, by channel 2, and the waits */
    for (i = 0; i < ARRAY_SIZE(rates); i++) {
        for (r = 0; r < 8; r++) {
            sprintf(nm, "channel 2, %lu Hz, run %u", rates[i], r);
            fresh(nm, rates[i]);
            init_entry(1000);
            check_cal(rates[i]);
            check(cal_agreed && cal_reads == 2, "two readings agreeing");
            /* the waits of 10 ms and more in the first run only, and the one of a
               second at the lowest and the highest rate (its count near 2^32) */
            for (j = 0; j < ARRAY_SIZE(waits); j++)
                if (waits[j] < 10000 || (r == 0 && (waits[j] < 1000000 || i == 0 || i == ARRAY_SIZE(rates) - 1)))
                    udelay_case(waits[j], 1);
        }
    }

    /* 2. channel 2's output not shown in port 61h: channel 0 counted, in mode
       2 and 3, at the BIOS's divisor and at others a program wrote before
       INIT, near 65,536 among them, each at twelve places of channel 0's
       period at INIT, so that readings cross a reload; the reloads the
       readings crossed are counted, and at each divisor some must be */
    {
        static const u32 divs[] = { 65536, 65534, 64000, 61440, 61438, 60000, 32768, 11932, 2000, 1194 };
        unsigned k, seen;
        for (i = 0; i < ARRAY_SIZE(divs); i++) {
            for (r = 0; r < 2; r++) {
                seen = 0;
                for (j = 0; j < 4; j++) {
                    for (k = 0; k < 12; k++) {
                        sprintf(nm, "channel 0, divisor %lu, mode %d, %lu Hz, place %u", divs[i], r ? 2 : 3, rates[j * 5], k);
                        fresh(nm, rates[j * 5]);
                        ch2_shows = 0;
                        D0 = divs[i];
                        m3 = !r;
                        ch0_off = (u64)D0 * k / 12;
                        init_entry(0);
                        check_cal(rates[j * 5]);
                        seen += reloads;
                        if (k == 0) udelay_case(1000, 1);
                    }
                }
                sprintf(nm, "channel 0, divisor %lu, mode %d", divs[i], r ? 2 : 3);
                check(seen > 0, "no reading crossed a reload");
            }
        }
    }

    /* 2a. channel 0 counted, a stop of the processor in its loop at the first
       count read within 40 clocks before a reload, or after one: once in the
       calibration, the error within the bounds (the reading it falls in only
       lengthens, and the shorter is kept), and in every reading, the
       calibration then never more than 1,000 ppm low (the clock never fast) */
    {
        static const u32 sdivs[] = { 65536, 64000, 32768, 2000 };
        static const u64 slen[] = { 500000ULL, 3000000ULL, 90000000ULL };
        unsigned k, e2, pl, made;
        long ppm;
        for (i = 0; i < ARRAY_SIZE(sdivs); i++)
            for (r = 0; r < 2; r++)
                for (j = 0; j < ARRAY_SIZE(slen); j++)
                    for (k = 0; k < 2; k++)
                        for (e2 = 0; e2 < 2; e2++) {
                            made = 0;
                            for (pl = 0; pl < 24; pl++) {
                                sprintf(nm, "channel 0, divisor %lu, mode %d, a %lu us stop %s a reload, %s, place %u",
                                        sdivs[i], r ? 2 : 3, (u32)(slen[j] / 1000), k ? "after" : "before",
                                        e2 ? "in every reading" : "once", pl);
                                fresh(nm, 99999999UL);
                                ch2_shows = 0;
                                D0 = sdivs[i];
                                m3 = !r;
                                ch0_off = (u64)D0 * pl / 24;
                                c0stop_ns = slen[j];
                                c0stop_after = k;
                                c0stop_every = e2;
                                init_entry(0);
                                made += c0stops;
                                if (!e2) {
                                    check_cal(99999999UL);
                                } else {
                                    ppm = cal_ppm(99999999UL);
                                    check(ppm >= -1000, "the calibration more than 1,000 ppm low with a stop in every reading");
                                }
                            }
                            check(made > 0, "no stop made at any place");
                        }
    }

    /* 2c. channel 0 counted, a stop of the processor at the loop's first read
       that ends a few clocks before the reload that follows, so that the
       first step is long and a reload comes next: once, the error within the
       bounds; in every reading, the calibration never more than 1,000 ppm low */
    {
        static const u32 fdivs[] = { 65536, 64000, 32768, 11932, 2000, 1194 };
        unsigned e2, pl, made;
        for (i = 0; i < ARRAY_SIZE(fdivs); i++)
            for (r = 0; r < 2; r++)
                for (e2 = 1; e2 <= 2; e2++) {
                    made = 0;
                    for (pl = 0; pl < 12; pl++) {
                        sprintf(nm, "channel 0, divisor %lu, mode %d, a stop at the first read up to a reload, %s, place %u",
                                fdivs[i], r ? 2 : 3, e2 == 2 ? "in every reading" : "once", pl);
                        fresh(nm, 99999999UL);
                        ch2_shows = 0;
                        D0 = fdivs[i];
                        m3 = !r;
                        ch0_off = (u64)D0 * pl / 12;
                        c0first = (int)e2;
                        init_entry(0);
                        made += c0stops;
                        if (e2 == 1) check_cal(99999999UL);
                        else check(cal_ppm(99999999UL) >= -1000, "the calibration more than 1,000 ppm low with a stop in every reading");
                    }
                    check(made > 0, "no stop made at any place");
                }
    }

    /* 2b. a stop of the processor right after channel 2's count is written,
       in the first reading and in every reading: the reading lengthened, so
       the shorter kept, or every reading long (the clock slow, never fast) */
    fresh("a 90 ms stop at channel 2's count, the first reading", 200000000UL);
    wstop = 1;
    init_entry(0);
    check_cal(200000000UL);
    fresh("a 90 ms stop at channel 2's count, every reading", 200000000UL);
    wstop = 2;
    init_entry(0);
    check(cal_ppm(200000000UL) > 0, "the calibration low with a stop at every count");

    /* 3. a stop of the processor (an SMI; an emulator's thread not run) in
       the first reading, in the second, and in the first and the third: the
       shorter kept, the error within the bounds; the stops made are counted
       (two clean readings in a row end the calibration, so a stop armed in a
       later reading is never reached) */
    for (i = 0; i < 2; i++) {
        sprintf(nm, "a 90 ms stop in reading %u", i + 1);
        fresh(nm, 200000000UL);
        stop_in = 1UL << i;
        init_entry(0);
        check_cal(200000000UL);
        check(cal_reads == 3 && stops_done == 1, "three readings, one stop");
    }
    fresh("a 90 ms stop in readings 1 and 3", 200000000UL);
    stop_in = 0x05;
    init_entry(0);
    check_cal(200000000UL);
    check(cal_reads == 4 && stops_done == 2, "four readings, two stops");
    /* the same stop in two readings in a row: they agree, and the
       calibration is as long as the stop makes it (a limit: the clock about
       ten times slow, every wait and timeout ten times long) */
    fresh("a 90 ms stop in readings 1 and 2", 200000000UL);
    stop_in = 0x03;
    init_entry(0);
    lo_reads = cal_ppm(200000000UL);
    check(cal_reads == 2 && stops_done == 2 && lo_reads > 8000000L && lo_reads < 10000000L, "the calibration about ten times high, as the limit says");
    /* the same stop in every reading: the first two agree, as in readings 1
       and 2 (the same limit) */
    fresh("a 90 ms stop in every reading", 200000000UL);
    stop_in = 0xFF;
    init_entry(0);
    lo_reads = cal_ppm(200000000UL);
    check(lo_reads > 8000000L, "the calibration about ten times high, as the limit says");

    /* 4. the counter stopped for a part of each reading (a processor whose
       counter stops in a sleep state or under a stop-clock throttle): every
       reading shortened, the calibration low by that part and the clock fast
       by it (a limit, not detected) */
    fresh("the counter stopped 3 ms in each reading", 200000000UL);
    cstop_ns = 3000000ULL;
    init_entry(0);
    lo_reads = cal_ppm(200000000UL);
    check(lo_reads < -250000L && lo_reads > -350000L, "the calibration about 30 per cent low, as the limit says");

    /* 5. the clock in milliseconds: at each rate, gaps from 1 ms to an hour,
       and across 2^32 ms of the counter (49.7 days), where WINUSB's quotient
       wraps */
    for (i = 0; i < ARRAY_SIZE(rates); i++) {
        sprintf(nm, "plat_ms, %lu Hz", rates[i]);
        fresh(nm, rates[i]);
        ms0 = 0xFFFFF000UL + rnd();
        init_entry(ms0);
        check_ms("at the base");
        a = plat_ms();
        for (j = 0; j < 40; j++) {
            adv(1000000ULL * (1 + rnd() % 997));
            check_ms("a gap under a second");
            b = plat_ms();
            check(b - a < 0x80000000UL, "plat_ms went back");
            a = b;
        }
        adv(3600ULL * NS);
        check_ms("an hour on");
        adv_to_ms(4294967296ULL - 5000);
        check_ms("5 s before 2^32 ms");
        adv_to_ms(4294967295ULL);
        check_ms("1 ms before 2^32 ms");
        adv_to_ms(4294967296ULL);
        check_ms("at 2^32 ms");
        adv_to_ms(4294967296ULL + 5000);
        check_ms("5 s after 2^32 ms");
        adv_to_ms(4294967296ULL * 4 + 777);
        check_ms("four times 2^32 ms on");
    }

    /* 6. a rate that changes after INIT: the clock follows the counter's
       counts at the calibrated rate, so at half the rate a wait takes twice
       as long, and at twice the rate half as long (a limit, not detected) */
    fresh("the rate halved after INIT", 400000000UL);
    init_entry(0);
    set_rate(200000000UL, 0);
    a = plat_ms();
    adv(1000ULL * 1000000ULL);
    b = plat_ms();
    check(b - a >= 499 && b - a <= 501, "a second of real time read as 500 ms");
    check(udelay_case(1000, 0) >= 1990000ULL, "a 1 ms wait taking 2 ms");
    check_ms("after the change");
    fresh("the rate doubled after INIT", 200000000UL);
    init_entry(0);
    set_rate(400000000UL, 0);
    a = plat_ms();
    adv(1000ULL * 1000000ULL);
    b = plat_ms();
    check(b - a >= 1999 && b - a <= 2001, "a second of real time read as 2 s");
    {
        u64 d = udelay_case(1000, 0);
        check(d >= 490000ULL && d <= 520000ULL, "a 1 ms wait taking 0.5 ms");
    }

    /* 7. the counter stopped after INIT: the clock stands, and a wait does
       not end while it is stopped (a limit, not detected: interrupts off,
       the call does not return) */
    fresh("the counter stopped after INIT", 200000000UL);
    init_entry(0);
    adv(5ULL * NS);
    a = plat_ms();
    set_rate(0, 0);
    adv(60ULL * NS);
    b = plat_ms();
    check(a == b, "the clock stands while the counter is stopped");
    guard = t + 10ULL * NS;
    if (!setjmp(hold_jb)) plat_udelay(100);
    check(held, "a wait held while the counter is stopped");
    held = 0;
    guard = ~0ULL;
    set_rate(200000000UL, 0);
    a = plat_ms();
    adv(1000ULL * 1000000ULL);
    b = plat_ms();
    check(b - a >= 999 && b - a <= 1001, "the clock runs again from where it stood");

    /* 8. the counter set to 0 after INIT (a suspend outside APM's path,
       record 0002, section 4.15): what plat_ms then gives is the counter's
       counts taken modulo 2^64, as WINUSB's; checked only as that rule */
    fresh("the counter set to 0 after INIT", 200000000UL);
    init_entry(0);
    adv(5ULL * NS);
    set_rate(200000000UL, 1);
    adv(1ULL * NS);
    check_ms("after the counter was set to 0");

    printf("tscmodel: the calibration's error at INIT, by channel 2 %ld to %ld ppm, by channel 0 %ld to %ld ppm\n",
           worst[0][0], worst[0][1], worst[1][0], worst[1][1]);
    printf("tscmodel: %u checks, %u failures\n", checks, failures);
    return failures != 0;
}
