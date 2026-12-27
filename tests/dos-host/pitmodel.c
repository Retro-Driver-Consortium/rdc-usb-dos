/* pitmodel.c - the PIT clock of src/dos/rdcupit.c run against a model of PIT
   channel 0 and of IRQ0's bits in the PIC, on the build host.

   Written new in rdc-usb-dos (design record 0002, section 1, "The check
   before use", as section 4.20 carries it out; roadmap task 12.5); test code,
   not a driver of this project. Built by scripts\build.ps1 -Target src with
   Open Watcom 2 as a console program for the build host, with rdcupit.c
   compiled beside it with RDCU_PIT_MODEL defined, and run; a failure stops
   the build.

   The model: time t in PIT input clocks; channel 0 reloads at the end of each
   period, where its output rises and IRQ0 is raised; each port access takes a
   few clocks (a fixed pseudo-random sequence of 1 to 3). Mode 2 counts D down
   to 1, its output low for the last clock; mode 3 counts down by two from D
   in each half, the output high in the first half, and with an odd D as the
   8254's data sheet has it (below, count_now). Another program's writes are
   modelled as the data sheet has them (write_cw, write_count): a count alone
   loaded at the next reload, of a period in mode 2 and of a half period in
   mode 3; a control word resetting the counter at once, OUT high, the status
   showing the new mode and a null count until a count is written and loaded
   on the next clock. The read-back command
   latches the status byte and the count. The PIC holds one edge in its
   request register while interrupts are off (inside a call into the image,
   or held off by another program between calls); with interrupts on, an edge
   is taken at once and the shell's hook counts it (N), unless a handler ahead
   of it in the chain is modelled as running (the in-service bit then set, N
   not yet counted). An emulator's late IRQ0 is modelled too: each edge shown
   to the PIC a random time after the count reloads, up to a stated bound, as
   QEMU was read to do under TCG (docs/testing/dos-host-third-milestone.md).

   Each case checks, at every reading the clock makes inside a call, the rules
   of record 0002, section 4.20: that T is the time since the epoch's edge
   exactly (at the BIOS divisor) or within a stated part of it and never ahead
   (at a smaller divisor, which is measured, not known), that the milliseconds
   agree with T, and that T never goes back; with the late IRQ0, that T is
   never ahead of the time and never a period or more behind it, and is exact
   again once the late edges are shown; after a gap beyond the limit, inside a
   call or between calls with IRQ0 held off, that T has lost exactly the whole
   periods the rules say and is exact again from there; with a divisor near
   65,536 or written faster, that T runs fast by no more than the stated part;
   and at every reading, that a count beyond the divisor's slack and another
   mode are detected by the first reading that shows them, and that a case
   which changes nothing detects nothing. The BIOS tick count is not read by
   the clock (a read of a port the model does not know stops the test); the
   uses of section 1's table while the clock is invalid, and its cross-checks,
   are not carried out by rdcupit.c (section 4.20) and are not checked here. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "pitmodel.h"
#include "../../src/dos/rdcupit.h"

typedef unsigned long long u64;

/* ---- the model ---- */
static u64 t;                   /* now, in input clocks */
static u32 MD;                  /* the count the counter runs with, N */
static int Mm3;                 /* mode 3, else mode 2: as the last control word wrote it */
static int ph;                  /* the phase: 0 OUT high (mode 3's first half; mode 2's
                                   period), 1 OUT low (mode 3's second half), 2 a control
                                   word written and no count yet (null count), 3 a count
                                   written after a control word, loaded at the next clock */
static u64 ph_start, ph_end;    /* the phase's first clock, and the clock it ends at */
static u32 frozen;              /* the count read while no count is loaded (phases 2, 3) */
static u32 pend;                /* a count written while counting, not yet loaded (0: none) */
static int null_count;          /* the status byte's null count bit */
static u64 next_edge;           /* the next rising edge of OUT, while nothing is written */
static u32 edges;               /* the rising edges of OUT since the start */
static int ints_on = 1;         /* interrupts enabled: between calls */
static int irr, isr;            /* IRQ0's bits */
static int ahead;               /* a handler ahead of the shell's hook runs: edges wait in service */
static u32 N;                   /* the shell's count of IRQ0s */
static int ocw3_isr;
static u32 latch[3], nlatch, ilatch;
static u64 t_latch;             /* when the last read-back latched */
static u32 latched_count;       /* the count it latched, as read: 0 to 65,535 */
static u32 latched_edges;       /* the rising edges before it latched */
static int in_init;             /* inside rdcu_pit_init */
static u32 zero_init, zero_calls; /* counts read as 0: at init below 65,536; in calls at any divisor */
static u32 seq = 12345;
static u32 accesses;
static u32 access_fixed;        /* each port access this many clocks, where not 0 */
static u32 late_max;            /* an edge shown to the PIC up to this many clocks late */
static u32 late_fixed;          /* or exactly this many, when not 0 */
static u64 shows[16];           /* the late edges' times of showing */
static u32 nshows;
static u32 pass_every, pass_n;  /* a hook ahead of the shell's passes on one IRQ0 in pass_every
                                   and ends the rest itself (0: it passes every one on; rtcmodel.c) */

static u32 rnd(void)
{
    seq = seq * 1103515245UL + 12345UL;
    return (seq >> 16) & 0x7FFF;
}

/* the shell's hook reached: it counts the IRQ0 first, then chains */
static void hook_count(void)
{
    if (!pass_every || ++pass_n % pass_every == 0) N++;
}

static void take_edge(void)
{
    if (ints_on && !ahead && !isr) {
        hook_count();           /* the hook counts it first, then chains */
    } else if (ints_on && ahead && !isr) {
        isr = 1;                /* taken, but the hook has not been reached yet */
    } else {
        irr = 1;                /* held: one edge only */
    }
}

/* a rising edge of OUT: IRQ0 raised, at once or, as an emulator may, late */
static void rise(void)
{
    u32 late = late_fixed ? late_fixed : late_max ? rnd() % late_max : 0;
    edges++;
    if (late && nshows < 16) shows[nshows++] = t + late;
    else take_edge();
}

/* the phases' lengths (the 8254's data sheet, "Mode 3 is implemented as
   follows"): mode 2 a period of N clocks; mode 3 OUT high for (N + 1) / 2
   clocks and low for N / 2, the same halves for an even N */
static u64 ph_len(int p)
{
    if (!Mm3) return MD;
    return p ? MD / 2 : (MD + 1) / 2;
}

static void upd_next(void)
{
    if (ph == 1 || (ph == 0 && !Mm3)) next_edge = ph_end;
    else if (ph == 0) next_edge = ph_end + MD / 2;
    else next_edge = ~0ULL;
}

/* the phase ends at t: the counter reloads; a count written while counting is
   loaded at the end of a half period in mode 3 and of a period in mode 2 (the
   data sheet's Mode 2 and Mode 3, "Writing a new count while counting") */
static void phase_end(void)
{
    if (ph == 3) {
        ph = 0;                 /* the count loaded: OUT already high, no edge */
        null_count = 0;
    } else if (!Mm3 || ph == 1) {
        ph = 0;
        rise();
    } else {
        ph = 1;                 /* OUT falls */
    }
    if (pend) {
        MD = pend;
        pend = 0;
        null_count = 0;
    }
    ph_start = t;
    ph_end = t + ph_len(ph);
    upd_next();
}

static void advance(u64 dt)
{
    u64 end = t + dt;
    for (;;) {
        u32 i, first = 0;
        u64 when = ph < 2 || ph == 3 ? ph_end : ~0ULL;
        for (i = 0; i < nshows; i++)
            if (shows[i] < when) {
                when = shows[i];
                first = i + 1;
            }
        if (when > end) break;
        t = when;
        if (first) {
            shows[first - 1] = shows[--nshows];
            take_edge();
        } else {
            phase_end();
        }
    }
    t = end;
}

/* interrupts on again: the held edge taken */
static void sti(void)
{
    ints_on = 1;
    if (irr && !isr) {
        irr = 0;
        if (ahead) isr = 1;
        else hook_count();
    }
}

#ifndef RDCU_RTC_MODEL
/* the handler ahead finishes: it calls down to the hook, which counts */
static void ahead_done(void)
{
    if (isr) {
        isr = 0;
        N++;
    }
    ahead = 0;
    if (irr && ints_on) {
        irr = 0;
        N++;
    }
}
#endif

/* the count as read (0 for 65,536) and the output k clocks into the phase, as
   the data sheet's Figures 17 and 18 show them: mode 2 N, N - 1, ... 1, OUT
   low for the last clock; mode 3 with an even N, N, N - 2, ... 2 in each half;
   with an odd N, N - 1, N - 3, ... 2 and then 0 for one clock with OUT high,
   and N - 1, ... 2 with OUT low */
static void count_now(u32 *c, u32 *out)
{
    u32 k = (u32)(t - ph_start);
    if (ph >= 2) {
        *c = frozen;
        *out = 1;
    } else if (!Mm3) {
        *c = MD - k;
        *out = k != MD - 1;
    } else if (!(MD & 1)) {
        *c = MD - 2 * k;
        *out = ph == 0;
    } else if (ph == 0 && k == (MD - 1) / 2) {
        *c = 0;
        *out = 1;
    } else {
        *c = MD - 1 - 2 * k;
        *out = ph == 0;
    }
    *c &= 0xFFFF;
}

/* another program writes channel 0. A control word resets the counter at once,
   OUT going high (a rising edge where it was low), the status showing the new
   mode and a null count, the count read not moving until a count is written
   ("Operation Common to All Modes", "Programming"; Figure 12). A count written
   after it is loaded on the next clock and counting starts with OUT high; a
   count written while counting waits for the reload (phase_end). */
static void write_cw(int m3)
{
    u32 c, out;
    count_now(&c, &out);
    frozen = c;
    Mm3 = m3;
    null_count = 1;
    pend = 0;                   /* the count registers cleared ("Count Register": CRM and CRL
                                   are cleared when the Counter is programmed) */
    if (!out) rise();
    ph = 2;
    upd_next();
}

static void write_count(u32 n)
{
    null_count = 1;
    if (ph == 2) {
        MD = n;
        ph = 3;
        ph_end = t + 1;
        ph_start = t + 1;
    } else {
        pend = n;
    }
}

u32 pit_inb(u32 port)
{
    advance(access_fixed ? access_fixed : 1 + rnd() % 3);
    accesses++;
    if (port == 0x20) return ocw3_isr ? (u32)isr : (u32)irr;
    if (port == 0x40 && ilatch < nlatch) return latch[ilatch++];
    fprintf(stderr, "pitmodel: unexpected read of port %lx\n", port);
    exit(2);
    return 0;
}

void pit_outb(u32 port, u32 v)
{
    advance(access_fixed ? access_fixed : 1 + rnd() % 3);
    accesses++;
    if (port == 0x20 && (v == 0x0A || v == 0x0B)) {
        ocw3_isr = v == 0x0B;
        return;
    }
    if (port == 0x43 && v == 0xC2) {
        u32 c, out;
        count_now(&c, &out);
        t_latch = t;
        latch[0] = (out << 7) | ((u32)null_count << 6) | (3u << 4) | ((Mm3 ? 3u : 2u) << 1);
        latched_count = c;
        if (!c) {
            if (!in_init) zero_calls++;
            else if (MD != 0x10000UL) zero_init++;
        }
        latched_edges = edges;
        latch[1] = c & 0xFF;
        latch[2] = (c >> 8) & 0xFF;
        nlatch = 3;
        ilatch = 0;
        return;
    }
    fprintf(stderr, "pitmodel: unexpected write %lx to port %lx\n", v, port);
    exit(2);
}

#ifndef RDCU_RTC_MODEL
/* the model's log, and from here on its checks and cases: rtcmodel.c includes
   this file with RDCU_RTC_MODEL defined for the model above, and has its own */
void rdcu_log(const char *s)
{
    fputs(s, stdout);
}

void rdcu_logu(u32 v)
{
    printf("%lu", v);
}

/* ---- the checks ---- */
static u64 e0;                  /* the epoch's edge */
static u64 offset;              /* the periods T is known to have lost (a gap beyond the limit) */
static u32 Tlast, failures, checks;
static double tol;              /* the part of T a reading may be off by */
static int lenient;             /* 1: late IRQ0, T never ahead and less than a period behind;
                                   2: T never ahead; 4: T checked by the case; 5: a divisor
                                   near 65,536 taken as 65,536, T never behind, and ahead by
                                   at most the part it was off by and a period's offset;
                                   7: a faster rate written, T against D / D' (r_T0, r_w0);
                                   6: a control word written while running, T ahead by less
                                   than cw_periods periods */
static u32 r_T0, r_d2, r_slack; /* lenient 7: T and the divisor written at the change, the */
static u64 r_w0;                /* periods of offset allowed, and when the change was read */
static u32 cw_periods;          /* 1, or 2 where a call read the null count between the control
                                   word and the count */
static int lag_next;            /* the next reading measures a loss of whole periods */
static u64 lag_lo, lag_hi;      /* its bounds, in clocks (lag_exact: worked out from the next three) */
static int lag_exact;           /* the loss worked out from the reading before the gap: */
static u64 lag_tb;              /* when it latched */
static u32 lag_eb;              /* the reloads before it */
static u64 lag_in;              /* the loss inside the call */
static int watch;               /* each reading checked for its detections */
static u32 exact, readings_all;
static const char *cname;
static u32 case_failures;       /* failures before the current case */

static void fail(const char *what, u64 want, u32 got)
{
    if (failures < 20)
        printf("FAIL %s: %s: want %llu, got %lu (t %llu)\n", cname, what, want, got, t);
    failures++;
}

/* the detections at the reading just made: a count above the divisor taken
   (beyond the measurement's slack) and a mode other than the one measured,
   each counted by the first reading that shows it */
static void check_detect(void)
{
    u32 st = latch[0], c = latched_count;
    if (!watch) return;
    checks++;
    if (!c) c = rdcu_pit.mode == 3 && rdcu_pit.divisor < 0x10000UL ? 0 : 0x10000UL;
    if (c > rdcu_pit.divisor + 16 && !rdcu_pit.above_d)
        fail("a count above the divisor detected at its first reading", c, rdcu_pit.divisor);
    if (((st >> 1) & 3) != rdcu_pit.mode && !rdcu_pit.mode_seen)
        fail("another mode detected at its first reading", (st >> 1) & 3, rdcu_pit.mode);
}

/* a reading inside a call, checked */
static void check_reading(void)
{
    u32 T = rdcu_pit_clk();
    u64 want;
    u32 w32;
    int zero;
    check_detect();
    if (lag_next) {
        /* a gap beyond the limit: whole periods lost, within the case's bounds */
        u64 lag = (u64)(u32)((u32)(t_latch - e0 - offset) - T);
        lag_next = 0;
        checks++;
        if (lag_exact) {
            /* E edges between the two readings, of which the phase counts
               one where the place in the period went down */
            u32 E = latched_edges - lag_eb;
            int wrapped = (t_latch - e0) % MD < (lag_tb - e0) % MD;
            lag_lo = lag_hi = lag_in = E && wrapped ? (u64)(E - 1) * MD : (u64)E * MD;
            lag_exact = 0;
        }
        if (lag % MD || lag < lag_lo || lag > lag_hi)
            fail("the periods lost by a gap beyond the limit", lag_lo, (u32)lag);
        else offset += lag;
    }
    want = t_latch - e0 - offset;
    w32 = (u32)want;
    checks++;
    readings_all++;
    if (T == w32) exact++;
    zero = latched_count == 0 && Mm3;
    if (lenient == 4) {
        /* checked by the case */
    } else if (lenient == 7) {
        /* a faster rate written: T fast by D / D' at most, with the stated
           periods of offset, and never slower than the time but for one */
        u64 w = t_latch - r_w0;
        u32 dT = T - r_T0;
        if ((double)dT > (double)w * rdcu_pit.divisor / r_d2 + (double)r_slack * rdcu_pit.divisor)
            fail("T fast by D / D' at most", w, dT);
        if ((u64)dT + rdcu_pit.divisor < w) fail("T never slower than the time", w, dT);
    } else if (zero && (lenient == 0 || lenient == 1)) {
        /* a count of 0 in mode 3 that its history may not place (rdcupit.c,
           zero_place): never ahead, less than a period behind */
        if ((s32)(T - w32) > 0) fail("T ahead of the time at a count of 0", want, T);
        if ((s32)(w32 - T) >= (s32)MD) fail("T a period or more behind at a count of 0", want, T);
    } else if (lenient) {
        if (lenient != 5 && lenient != 6 && (s32)(T - w32) > 0) fail("T ahead of the time", want, T);
        if (lenient == 6 && (s32)(T - w32) >= (s32)(cw_periods * rdcu_pit.divisor))
            fail("T ahead by more than the periods a control word allows", want, T);
        if (lenient == 1 && (s32)(w32 - T) >= (s32)MD) fail("T a period or more behind", want, T);
        if (lenient == 5 && (s32)(w32 - T) > (zero ? (s32)MD - 1 : 4)) fail("T behind the time", want, T);
        if (lenient == 5 && (double)(s32)(T - w32) > (double)want * (65536.0 - MD) / MD + (65536.0 - MD) + 4.0)
            fail("T ahead by more than the divisor's part", want, T);
    } else if (tol == 0.0) {
        if (T != w32) fail("T", want, T);
    } else {
        double d = (double)(s32)(T - w32);
        if ((s32)(T - w32) > 0) fail("T ahead of the time", want, T);
        if (d < 0) d = -d;
        if (d > tol * (double)want + 4.0) fail("T within the tolerance", want, T);
    }
    if ((s32)(T - Tlast) < 0) fail("T went back", Tlast, T);
    Tlast = T;
}

static void check_ms(void)
{
    u32 ms = rdcu_pit_ms();
    u64 want = (t_latch - e0 - offset) * 1000ULL / 1193182ULL;
    check_detect();
    checks++;
    if (tol == 0.0 && !lenient && ms != (u32)want) fail("ms", want, ms);
}

static void enter(void)
{
    ints_on = 0;
    rdcu_pit_enter();
    check_detect();
}

static void leave(void)
{
    rdcu_pit_leave();
    check_detect();
    sti();
}

/* no detection in a case that changes nothing: no count above the divisor,
   no other mode, N + p never lower than before */
static void quiet(void)
{
    checks++;
    if (rdcu_pit.above_d || rdcu_pit.mode_seen || rdcu_pit.shown_back)
        fail("no detection", 0, rdcu_pit.above_d + rdcu_pit.mode_seen + rdcu_pit.shown_back);
}

/* a call with n readings dt clocks apart */
static void call(int n, u64 dt)
{
    int i;
    enter();
    for (i = 0; i < n; i++) {
        check_reading();
        if (i == n / 2) check_ms();
        advance(dt);
    }
    leave();
}

static void setup(const char *name, u32 d, int m3, u64 t0, double tl)
{
    u32 r;
    if (cname && failures != case_failures)
        printf("pitmodel: %s: %lu failures\n", cname, failures - case_failures);
    case_failures = failures;
    cname = name;
    MD = d;
    Mm3 = m3;
    t = t0;
    /* counting since long before t0, a period ending at each multiple of d */
    ph_start = t0 - t0 % d;
    ph = 0;
    ph_end = ph_start + ph_len(0);
    if (ph_end <= t0) {
        ph = 1;
        ph_start = ph_end;
        ph_end = ph_start + ph_len(1);
    }
    pend = 0;
    null_count = 0;
    upd_next();
    ints_on = 0;                /* the init call */
    irr = isr = ahead = 0;
    nshows = 0;
    late_max = 0;
    late_fixed = 0;
    lenient = 0;
    offset = 0;
    lag_next = 0;
    watch = 1;
    N = 1000;
    tol = tl;
    Tlast = 0;
    memset(&rdcu_pit, 0, sizeof(rdcu_pit));
    in_init = 1;
    r = rdcu_pit_init(&N);
    in_init = 0;
    if (r != 0) {
        fail("init", 0, r);
        return;
    }
    /* the epoch's reading latched last; its edge is the one before it */
    e0 = t_latch - t_latch % d;
    if (tol == 0.0 && rdcu_pit.divisor != d) fail("the divisor measured", d, rdcu_pit.divisor);
    leave();
}

static void ms_gap(double ms)
{
    advance((u64)(ms * 1193.182));
}

static void case_basic(const char *name, u32 d, int m3, double tl)
{
    int i;
    setup(name, d, m3, 777777ULL + d, tl);
    for (i = 0; i < 40; i++) {
        call(10, 1193);         /* 10 readings 1 ms apart */
        ms_gap(i % 4 == 0 ? 30.0 : i % 4 == 1 ? 55.0 : i % 4 == 2 ? 200.0 : 3000.0);
    }
    /* readings near the limit inside a call: 40 ms apart at the BIOS divisor */
    for (i = 0; i < 10; i++) {
        call(8, (u64)d * 3 / 4);
        ms_gap(7.0);
    }
    quiet();
}

/* a call several periods long: the PIC holds one edge, the phase counts the
   rest, L carries them */
static void case_long(const char *name, u32 d, int m3)
{
    int i;
    setup(name, d, m3, 5000000ULL, 0.0);
    for (i = 0; i < 6; i++) {
        call(250, 20 * 1193);   /* 5 s with readings 20 ms apart */
        ms_gap(i * 13.0 + 1.0);
        call(3, 100);
        ms_gap(100.0);
    }
    if (rdcu_pit.l_max < 50) fail("the lost edges of a long call counted", 50, rdcu_pit.l_max);
    quiet();
}

/* an edge at a reading's own boundary: the call's first and last readings
   swept across an edge one clock at a time */
static void case_boundary(const char *name, u32 d, int m3)
{
    int k, j;
    setup(name, d, m3, 900000ULL, 0.0);
    for (k = -24; k <= 24; k++) {
        /* the first reading of the call near an edge */
        u64 e = next_edge;
        if (e + k <= t + 50) e += d;
        advance(e + k - t);
        call(2, 300);
        /* the last reading of a call near an edge */
        enter();
        check_reading();
        e = next_edge;
        if (e + k <= t + 50) e += d;
        advance(e + k - 10 - t);
        leave();
        for (j = 0; j < 2; j++) {
            ms_gap(3.0 + j);
            call(2, 200);
        }
    }
    if (rdcu_pit.boundary == 0) fail("an edge came during a reading at least once", 1, 0);
    quiet();
}

/* an IRQ0 pending at a call's return, and one in service at a reading: a
   handler ahead of the hook running with interrupts on when the image is
   called (from INT 28h, say) */
static void case_pending(const char *name, u32 d, int m3)
{
    int i;
    setup(name, d, m3, 3000000ULL, 0.0);
    for (i = 0; i < 20; i++) {
        /* a call that ends just after an edge: the edge pending at its return */
        enter();
        check_reading();
        advance(next_edge - t + 5);
        check_reading();
        leave();
        ms_gap(10.0);
        /* an edge taken by a handler ahead, the image called meanwhile */
        ahead = 1;
        advance(next_edge - t + 40);
        call(3, 500);
        ahead_done();
        ms_gap(20.0);
        call(3, 500);
        ms_gap(70.0 + i);
    }
    quiet();
}

/* an emulator that raises IRQ0 up to late clocks after the count reloads.
   With every gap between calls shorter than a period less the lateness, an edge
   the phase sees is counted at once and owed until it is shown: T stays exact
   but for the lateness itself, never ahead and never a period behind. A gap
   of more than a period whose last edge is still unshown at the next call
   cannot be told from a gap with one edge fewer: T then loses that period
   (it runs slow, never fast); the case counts how many were lost. */
static u32 lost_periods;

static void case_late(const char *name, u32 d, int m3, u32 late)
{
    int i;
    u64 behind;
    setup(name, d, m3, 2500000ULL, 0.0);
    late_max = late;
    lenient = 1;
    for (i = 0; i < 300; i++) {
        call(1 + i % 7, 300 + (i % 5) * 997);
        ms_gap(i % 3 == 0 ? 0.3 : i % 3 == 1 ? 13.0 : 40.0);
    }
    for (i = 0; i < 4; i++) {
        call(120, 20 * 1193);   /* a long call, the late edges among the lost */
        ms_gap(0.5);
    }
    /* quiet: every late edge shown; T exact again */
    late_max = 0;
    ms_gap(30.0);
    lenient = 0;
    for (i = 0; i < 5; i++) {
        call(4, 2000);
        ms_gap(20.0);
    }
    if (rdcu_pit.early_edges == 0) fail("an edge counted before it was shown at least once", 1, 0);
    /* a call that ends just after an edge whose IRQ0 comes after the call:
       the edge stays owed past the call's end and is not counted twice */
    lenient = 1;
    late_fixed = 4000;
    for (i = 0; i < 20; i++) {
        enter();
        check_reading();
        advance(next_edge - t + 30);
        check_reading();
        leave();
        ms_gap(1.0 + i % 3);
        call(2, 400);
        ms_gap(20.0);
        call(2, 400);
        ms_gap(9.0);
    }
    late_fixed = 0;
    late_max = 0;
    ms_gap(30.0);
    lenient = 0;
    for (i = 0; i < 3; i++) {
        call(3, 1000);
        ms_gap(15.0);
    }
    /* gaps longer than a period: T may lose a period at each, never gain one */
    late_max = late;
    lenient = 2;
    for (i = 0; i < 100; i++) {
        call(3, 700);
        ms_gap(i % 2 ? 70.0 : 130.0);
    }
    late_max = 0;
    ms_gap(30.0);
    call(1, 1);
    behind = (u64)rdcu_pit_clk();
    behind = (t_latch - e0) - behind;
    lost_periods += (u32)(behind / d);
    printf("pitmodel: %s: after 100 gaps longer than a period, T behind by %llu clocks (%llu periods)\n",
           name, behind, behind / d);
    quiet();
}

/* mode 3 with an odd divisor: the 8254 counts down by two from the even value
   below it, and reads 0 for the high half's last clock (its data sheet,
   Figure 18); the divisor is taken as an even value no greater than that one
   (section 4.4), never 65,536 for the 0, so that T runs slow by a clock a
   period and the measurement's own error, never fast. Several loadings, each
   measuring afresh, the 0 read while measuring by at least one. */
static void case_odd3(const char *name, u32 d)
{
    int k, i;
    u32 seen_zero = 0;
    for (k = 0; k < 8; k++) {
        setup(name, d, 1, 1300000ULL + 7919ULL * k, 0.0005);
        checks++;
        if (rdcu_pit.divisor > d - 1 || (rdcu_pit.divisor & 1))
            fail("an odd divisor in mode 3 taken as an even value below it", d - 1, rdcu_pit.divisor);
        if (zero_init) seen_zero++;
        zero_init = 0;
        for (i = 0; i < 12; i++) {
            call(10, 1193);
            ms_gap(i % 3 == 0 ? 30.0 : i % 3 == 1 ? 55.0 : 700.0);
        }
        for (i = 0; i < 4; i++) {
            call(8, (u64)d * 3 / 4);
            ms_gap(7.0);
        }
        quiet();
    }
    checks++;
    if (!seen_zero) fail("a count read as 0 while measuring in at least one loading", 1, 0);
}

/* another program writes channel 0 between calls: a count alone (cw 0),
   loaded at the next reload; or a control word and the count 40 clocks
   later (cw 1); or a control word, a call into the image while the count is
   not yet written (the null count), and the count (cw 2) */
static void reprogram(int m3, u32 d2, int cw)
{
    if (!cw) {
        write_count(d2);
        return;
    }
    write_cw(m3);
    if (cw == 2) {
        int keep = lenient;
        lenient = 4;            /* the count does not move: T is checked after */
        ms_gap(0.05);
        call(3, 200);
        lenient = keep;
    } else {
        advance(40);
    }
    write_count(d2);
}

/* the next clock the model reads 0 at: the high half's last with an odd count
   in mode 3, a reload of 65,536 otherwise; none while nothing counts */
static u64 next_zero(void)
{
    if (ph >= 2) return ~0ULL;
    if (Mm3 && (MD & 1)) return ph == 0 ? ph_end - 1 : ph_end + (MD + 1) / 2 - 1;
    return MD == 0x10000UL ? ph_end : ~0ULL;
}

/* n calls, each begun a few clocks before the next count of 0, so that the
   call's first reading or one inside it reads it */
static void zero_calls_run(int n)
{
    int i;
    for (i = 0; i < n; i++) {
        u32 back = 1 + (u32)(i % 24);
        u64 zt = next_zero();
        if (zt == ~0ULL) {
            ms_gap(1.0);
            continue;
        }
        while (zt < t + back + 1) {
            advance(zt - t + 2);
            zt = next_zero();
        }
        advance(zt - back - t);
        if (i & 1) {
            call(4, 1);
        } else {
            enter();
            advance(back > 12 ? back - 12 : 0);
            check_reading();
            check_reading();
            leave();
        }
        ms_gap(i % 3 == 0 ? 2.0 : i % 3 == 1 ? 9.0 : 31.0);
    }
}

/* counts read as 0 inside calls, in mode 3 with an odd divisor: the high
   half's last clock (the data sheet's Figure 18), placed by what was read
   before it (rdcupit.c, zero_place), never as a reload: T keeps the rules of
   the odd divisor (never ahead, within the part, or near 65,536 within rule
   6's part), and no edge is counted twice */
static void case_zero(const char *name, u32 d, int nearby)
{
    u32 z0, k, loads = nearby ? 4 : 1, rounded = 0;
    for (k = 0; k < loads; k++) {
        setup(name, d, 1, 2200000ULL + 15013ULL * k, 0.0005);
        /* near 65,536 the divisor is taken as 65,536 where the largest count
           read comes within 256 of it, else measured below (rules 3 and 6) */
        if (nearby && rdcu_pit.divisor == 0x10000UL) {
            lenient = 5;
            rounded++;
        }
        z0 = zero_calls;
        zero_calls_run(400 / loads);
        checks++;
        if (zero_calls - z0 < 10 / loads) fail("counts read as 0 inside calls", 10 / loads, zero_calls - z0);
        quiet();
    }
    if (nearby) printf("pitmodel: %s: taken as 65536 at %lu of %lu loadings\n", name, rounded, loads);
}

/* channel 0 written between the BIOS divisor and a small odd one, either
   way, a count alone (cw 0) or a control word and the count (cw 1), then
   counts of 0 read inside calls, short ones begun just before a 0 and long
   ones of close readings: to the odd one (faster), T fast by D / D' at most
   and never slower, its high half's 0 never counted as an edge; to
   65,536 (slower), never ahead (but for a control word's period), its
   reloads' 0 read as reloads */
static void case_trans(const char *name, u32 d, u32 d2, int cw)
{
    u32 z0;
    int i;
    setup(name, d, 1, 2600000ULL + 7001ULL * cw, d == 0x10000UL ? 0.0 : 0.0005);
    call(6, 1193);
    ms_gap(70.0);
    enter();
    r_T0 = rdcu_pit_clk();
    r_w0 = t_latch;
    Tlast = r_T0;
    leave();
    reprogram(1, d2, cw);
    if (d2 < d) {
        lenient = 7;
        r_d2 = d2;
        r_slack = cw ? 2 : 1;
    } else {
        lenient = cw ? 6 : 2;
        cw_periods = 1;
    }
    ms_gap(80.0);
    z0 = zero_calls;
    zero_calls_run(300);
    /* and calls of readings as close as they can be over two or more periods
       of the odd divisor, the PIC holding the real edge: the high half's 0 read
       now and then, never counted beside it */
    for (i = 0; i < 24; i++) {
        call(d2 < d ? 4000 : 400, 1);
        ms_gap(3.0 + i);
    }
    checks++;
    if (zero_calls - z0 < 10) fail("counts read as 0 inside calls, ten at least", 10, zero_calls - z0);
    if (d2 > d) {
        checks++;
        if (!rdcu_pit.above_d) fail("a slower rate detected", 1, 0);
    }
}

/* a count written while running, then a control word before it was loaded,
   then another count: the control word clears the first (the data sheet's
   "Count Register"), and the counter runs with the second */
static void case_rewrite(const char *name, int m3)
{
    int i;
    setup(name, 65536UL, m3, 3900000ULL, 0.0);
    call(4, 1193);
    ms_gap(3.0);
    write_count(11932UL);
    advance(50);
    write_cw(m3);
    advance(40);
    write_count(32768UL);
    lenient = 4;
    for (i = 0; i < 12; i++) {
        call(4, 1193);
        ms_gap(23.0);
        checks++;
        if (MD != 32768UL) fail("the count written after the control word runs", 32768UL, MD);
    }
}

/* a call's last reading with interrupts left off after it (the caller keeps
   them off, or another call follows at once): the PIC's request bit, already
   counted at that reading, stays set into the next call */
static void leave_cli(void)
{
    rdcu_pit_leave();
    check_detect();
}

/* calls that end in the high half with the edge that began it counted at
   their last reading and its request bit left set, interrupts off until the
   next call, which begins a few clocks before the high half's 0 of an odd
   divisor: that 0 at the call's first reading, the bit set but nothing new
   shown, must not count an edge of its own (rdcupit.c, join). Some exits
   turn interrupts on, some do not; every gap is shorter than the half */
static void case_cli(const char *name, u32 d, int nearby)
{
    int i;
    u32 z0;
    setup(name, d, 1, 2900000ULL, 0.0005);
    if (nearby && rdcu_pit.divisor == 0x10000UL) lenient = 5;
    z0 = zero_calls;
    for (i = 0; i < 300; i++) {
        u32 back = 1 + (u32)(i % 24);
        u64 zt;
        /* a call across the rising edge, ending early in the high half */
        if (next_edge < t + 400) advance(next_edge - t + 10);
        advance(next_edge - t - 300);
        enter();
        check_reading();
        advance(400);
        check_reading();
        advance(500 + (u64)(i % 7) * 300);
        check_reading();
        if (i % 4 == 3) leave();
        else leave_cli();
        /* the next call just before the high half's 0, interrupts as left */
        zt = ph_end - 1;
        if (ph != 0 || zt < t + back + 30) {
            sti();
            ms_gap(5.0);
            continue;
        }
        advance(zt - back - t);
        if (i & 1) {
            call(4, 1);
        } else {
            enter();
            advance((u64)(i % 37) * 11);    /* the readings inside after a delay */
            check_reading();
            check_reading();
            leave();
        }
        ms_gap(i % 3 == 0 ? 2.0 : i % 3 == 1 ? 9.0 : 31.0);
    }
    checks++;
    if (zero_calls - z0 < 10) fail("counts read as 0 inside calls, ten at least", 10, zero_calls - z0);
    checks++;
    if (!rdcu_pit.zero_skip) fail("a 0 at a call's first reading left to N and p at least once", 1, 0);
    quiet();
}

/* one call a period with interrupts kept off throughout (the request bit set
   once and counted, so that N and p never move again): each call's first
   reading lands on the high half's 0, its readings inside come after a delay
   that varies (0 to 39 clocks, then up to 2 ms), and its last reading is in
   the low half. The 0 follows a reading with OUT low, so an edge came between
   whichever it is: it must be counted, by the place going down, or the clock
   would stand still (rdcupit.c, zero_place). Every 50 rounds interrupts are
   turned on for a gap */
static void case_cli_low(const char *name, u32 d, int nearby)
{
    int i, j;
    u32 z0;
    setup(name, d, 1, 3300000ULL, 0.0005);
    if (nearby && rdcu_pit.divisor == 0x10000UL) lenient = 5;
    z0 = zero_calls;
    ints_on = 0;
    for (i = 0; i < 400; i++) {
        u32 back = 1 + (u32)(i % 13);
        u64 zt = next_zero();
        while (zt < t + back + 1) {
            advance(zt - t + 2);
            zt = next_zero();
        }
        advance(zt - back - t);
        ints_on = 0;
        rdcu_pit_enter();
        check_detect();
        advance(i < 200 ? (u64)(i % 40) : (u64)(i % 7) * 340);
        for (j = 0; j < 2; j++) check_reading();
        /* the low half: a third of it in */
        if (ph == 0) advance(ph_end - t + d / 6);
        check_reading();
        if (i % 50 == 49) {
            leave();
            ms_gap(3.0);
        } else {
            leave_cli();
        }
    }
    sti();
    checks++;
    if (zero_calls - z0 < 10) fail("counts read as 0 inside calls, ten at least", 10, zero_calls - z0);
    quiet();
}

/* a limit, not a rule (record 0002, section 4.20, rule 7): IRQ0 held off
   across calls at the BIOS divisor, the request bit set and counted, each
   call's first reading at a reload's 0 with OUT high (where it lands, the
   PIC showing nothing new), no reading inside, its last a quarter period in,
   OUT high again: T may stop advancing. Checked: once IRQ0 is delivered
   again, T has lost whole periods, no more than the edges while it was held
   off, never gained one (never ahead, no false edge), and counts exactly from
   there; across rounds of 40 calls each, in half of them every first reading
   on the reload's 0 (the port accesses timed exactly), in the rest where the
   accesses' times put it */
static void case_held(const char *name)
{
    int r, i, j;
    u32 z0, e, held = 0;
    setup(name, 65536UL, 1, 3700000ULL, 0.0);
    z0 = zero_calls;
    for (r = 0; r < 6; r++) {
        /* a call across an edge with interrupts left off after it: the
           request bit set and counted at its last reading */
        if (next_edge < t + 400) advance(next_edge - t + 10);
        advance(next_edge - t - 300);
        enter();
        check_reading();
        advance(900);
        check_reading();
        leave_cli();
        e = edges;
        access_fixed = (r & 1) ? 0 : 2;
        for (i = 0; i < 40; i++) {
            /* even rounds: port accesses of two clocks each, the first
               reading's count latched at the sixth access, on the reload */
            u32 back = (r & 1) ? 6 + (u32)((i + r) % 13) : 12;
            u64 ze = next_edge;
            advance(ze - back - t);
            ints_on = 0;
            rdcu_pit_enter();
            check_detect();
            advance(ze + 16384 - t);
            rdcu_pit_leave();
            check_detect();
        }
        access_fixed = 0;
        e = edges - e;
        held += e;
        /* IRQ0 delivered again */
        sti();
        ms_gap(7.0);
        lag_lo = 0;
        lag_hi = (u64)e * 65536UL;
        lag_next = 1;
        for (j = 0; j < 8; j++) {
            call(4, 1193);
            ms_gap(j % 2 ? 23.0 : 81.0);
        }
    }
    checks++;
    if (zero_calls - z0 < 10) fail("counts read as 0 at the calls' first readings, ten at least", 10, zero_calls - z0);
    printf("pitmodel: %s: %lu periods lost of %lu edges while IRQ0 was held off; %lu counts of 0 at first readings, %lu left to N and p\n",
           name, (u32)(offset / 65536UL), held, zero_calls - z0, rdcu_pit.zero_skip);
    quiet();
}

/* a divisor within 256 of 65,536 is taken as 65,536 (section 4.4), so that
   the BIOS divisor is taken exactly though the largest count read may fall a
   few short of it: a divisor that close but not 65,536 makes T run fast by
   the part it is off by, at most 256 / 65,280, about 0.4 per cent, written as
   a limit */
static void case_near(const char *name, u32 d, int m3)
{
    int i;
    setup(name, d, m3, 1700000ULL, 0.0005);
    lenient = 5;
    checks++;
    if (rdcu_pit.divisor != 65536UL) fail("a divisor within 256 of 65536 taken as 65536", 65536UL, rdcu_pit.divisor);
    for (i = 0; i < 16; i++) {
        call(10, 1193);
        ms_gap(i % 4 == 0 ? 30.0 : i % 4 == 1 ? 55.0 : i % 4 == 2 ? 200.0 : 3000.0);
    }
    quiet();
}

/* a gap beyond the limit inside a call (one reading missing): the phase
   cannot tell how many periods passed. Of the E edges in the gap the phase
   counts one where the place in the period went down; where the phase counts
   no edge in the whole call, the edge the PIC holds is counted at the call's
   end. So T loses E - 1 periods, or E, whole ones, exactly as worked out from
   the two readings and the call, and is exact again from there; it runs
   slow, never fast, and never goes back. Gaps just inside the limit lose
   nothing. Some calls begin just after an edge and read only briefly after
   the gap, so that the phase may count no edge in them. */
static void case_missing(const char *name, u32 d, int m3)
{
    static const double gaps[] = { 0.95, 1.05, 1.5, 1.99, 2.01, 2.7, 3.3, 7.25, 40.5 };
    int i, j;
    setup(name, d, m3, 4100000ULL, 0.0);
    for (i = 0; i < 9 * 8; i++) {
        u32 ph;
        if (i & 1) advance(next_edge - t + 200);
        ph = rdcu_pit.phase_edges;
        enter();
        for (j = 0; j < ((i & 1) ? 0 : 3); j++) {
            check_reading();
            advance(20 * 1193);
        }
        check_reading();
        lag_tb = t_latch;
        lag_eb = latched_edges;
        advance((u64)(gaps[(i / 2) % 9] * d) + (u64)(i / 18) * 4099);
        lag_exact = 1;
        lag_next = 1;
        for (j = 0; j < 3; j++) {
            check_reading();
            advance((i & 2) ? 20 * 1193 : 400);
        }
        leave();
        /* the loss as the call's end leaves it, at the next call's first reading */
        offset -= lag_in;
        lag_lo = lag_hi = lag_in && rdcu_pit.phase_edges == ph ? lag_in - MD : lag_in;
        lag_next = 1;
        ms_gap(5.0 + i % 4);
        call(4, 1193);
        ms_gap(60.0 + i);
        call(4, 1193);
    }
    quiet();
}

/* a gap of seconds between calls with IRQ0 held off: another program keeps
   interrupts off, or IRQ0 masked, the PIC holding one edge. Of the E edges in
   the gap the one held is counted when it is taken and the rest are lost:
   T loses exactly E - 1 periods, and is exact again from there. */
static void case_suppressed(const char *name, u32 d, int m3)
{
    int i;
    setup(name, d, m3, 6200000ULL, 0.0);
    for (i = 0; i < 6; i++) {
        u32 e;
        call(4, 1193);
        ms_gap(3.0 + i * 11.0);
        ints_on = 0;            /* not a call into the image */
        e = edges;
        ms_gap(2000.0 + 450.0 * i);
        e = edges - e;
        sti();
        ms_gap(1.0 + i);
        lag_lo = lag_hi = (u64)(e - 1) * d;
        lag_next = 1;
        call(6, 1193);
        ms_gap(80.0);
        call(6, 1193);
    }
    quiet();
}

/* the divisor written slower while running (a larger count): the counts
   above the divisor show it at the first reading that reads one beyond the
   slack; the clock goes on as measured (section 4.4), each period counted as
   D clocks where more passed, so T runs slow, never fast, and never goes
   back. Where a control word was written (cw 1, 2) the counter restarts
   mid-period: T may run ahead by less than a period once (two where a call
   read the null count between the control word and the count), then slow
   (section 4.20, rule 8) */
static void case_slower(const char *name, u32 d, int m3, u32 d2, int cw)
{
    int i;
    setup(name, d, m3, 2700000ULL + 3331ULL * cw, 0.0005);
    for (i = 0; i < 10; i++) {
        call(10, 1193);
        ms_gap(i % 2 ? 40.0 : 300.0);
    }
    quiet();
    reprogram(m3, d2, cw);
    lenient = cw ? 6 : 2;
    cw_periods = cw == 2 ? 2 : 1;
    for (i = 0; i < 30; i++) {
        /* readings 1 ms apart, or as close as they can be over two periods,
           so that a count just beyond the slack is read */
        if (d2 - d < 100) call(3000, 1);
        else call(10, 1193);
        ms_gap(i % 3 == 0 ? 5.0 : i % 3 == 1 ? 25.0 : 400.0);
    }
    checks++;
    if (!rdcu_pit.above_d) fail("a slower rate detected", 1, 0);
}

/* the divisor written faster while running (a smaller count): the count
   never rises above D, so the clock does not see it, and each period is
   counted as D clocks where fewer passed. T runs fast, by D / D2 at most,
   with an offset of less than a period where the first shorter period
   begins (two after a control word); never back, and never slower than the
   time. Written as a limit:
   on the PIT path no cross-check catches it (section 4.20). */
static void case_faster(const char *name, u32 d, int m3, u32 d2, int cw)
{
    int i, j;
    u32 T0, T;
    u64 w0, w;
    setup(name, d, m3, 3400000ULL + 5557ULL * cw, 0.0);
    for (i = 0; i < 6; i++) {
        call(6, 1193);
        ms_gap(70.0);
    }
    enter();
    T0 = rdcu_pit_clk();
    w0 = t_latch;
    leave();
    reprogram(m3, d2, cw);
    lenient = 4;
    for (i = 0; i < 40; i++) {
        enter();
        for (j = 0; j < 4; j++) {
            check_reading();
            T = Tlast;
            w = t_latch - w0;
            checks++;
            if ((double)(u32)(T - T0) > (double)w * d / d2 + (cw ? 2.0 : 1.0) * d) fail("T fast by D / D2 at most", w, T - T0);
            if ((u64)(u32)(T - T0) + d < w) fail("T never slower than the time", w, T - T0);
            advance(5 * 1193);
        }
        leave();
        ms_gap(i % 2 ? 10.0 : 120.0);
    }
    quiet();
}

/* the mode written while running (a control word, then the same count): the
   status byte shows it at the first reading after the control word; the clock goes on as measured, and T never goes
   back */
static void case_mode(const char *name, u32 d, int m3)
{
    int i;
    setup(name, d, m3, 1900000ULL, 0.0);
    for (i = 0; i < 6; i++) {
        call(6, 1193);
        ms_gap(70.0);
    }
    quiet();
    reprogram(!m3, d, 1);
    lenient = 4;
    for (i = 0; i < 20; i++) {
        call(6, 2000);
        ms_gap(i % 2 ? 9.0 : 90.0);
    }
    checks++;
    if (!rdcu_pit.mode_seen) fail("another mode detected", 1, 0);
}

int main(void)
{
    case_basic("mode 3, the BIOS divisor", 65536UL, 1, 0.0);
    case_basic("mode 2, the BIOS divisor", 65536UL, 0, 0.0);
    case_basic("mode 3, divisor 11932", 11932UL, 1, 0.0005);
    case_basic("mode 2, divisor 11932", 11932UL, 0, 0.0005);
    case_long("mode 3, a 5 s call", 65536UL, 1);
    case_long("mode 2, a 5 s call", 65536UL, 0);
    case_boundary("mode 3, edges at the readings' boundaries", 65536UL, 1);
    case_boundary("mode 2, edges at the readings' boundaries", 65536UL, 0);
    case_pending("mode 3, IRQ0 pending and in service", 65536UL, 1);
    case_pending("mode 2, IRQ0 pending and in service", 65536UL, 0);
    case_late("mode 2, IRQ0 up to 2.5 ms late", 65536UL, 0, 3000);
    case_late("mode 3, IRQ0 up to 2.5 ms late", 65536UL, 1, 3000);
    case_late("mode 2, IRQ0 up to 20 ms late", 65536UL, 0, 24000);
    case_basic("mode 2, divisor 11931 (odd)", 11931UL, 0, 0.0005);
    case_odd3("mode 3, divisor 11931 (odd)", 11931UL);
    case_odd3("mode 3, divisor 32767 (odd)", 32767UL);
    case_near("mode 3, divisor 65533 (odd) taken as 65536", 65533UL, 1);
    case_near("mode 2, divisor 65400 taken as 65536", 65400UL, 0);
    case_missing("mode 3, a reading missing inside a call", 65536UL, 1);
    case_missing("mode 2, a reading missing inside a call", 65536UL, 0);
    case_suppressed("mode 3, IRQ0 held off for seconds between calls", 65536UL, 1);
    case_suppressed("mode 2, IRQ0 held off for seconds between calls", 65536UL, 0);
    case_zero("mode 3, divisor 11931 (odd), counts of 0 inside calls", 11931UL, 0);
    case_zero("mode 3, divisor 32767 (odd), counts of 0 inside calls", 32767UL, 0);
    case_zero("mode 3, divisor 65533 (odd), counts of 0 inside calls", 65533UL, 1);
    case_zero("mode 3, divisor 65535 (odd), counts of 0 inside calls", 65535UL, 1);
    case_zero("mode 3, divisor 65281 (odd), counts of 0 inside calls", 65281UL, 1);
    case_trans("mode 3, 65536 written 11931 (a count alone)", 65536UL, 11931UL, 0);
    case_trans("mode 3, 65536 written 11931 (a control word)", 65536UL, 11931UL, 1);
    case_trans("mode 3, 11931 written 65536 (a count alone)", 11931UL, 65536UL, 0);
    case_trans("mode 3, 11931 written 65536 (a control word)", 11931UL, 65536UL, 1);
    case_rewrite("mode 3, a count, a control word and another count", 1);
    case_rewrite("mode 2, a count, a control word and another count", 0);
    case_cli("mode 3, divisor 11931 (odd), interrupts left off between calls", 11931UL, 0);
    case_cli("mode 3, divisor 32767 (odd), interrupts left off between calls", 32767UL, 0);
    case_cli("mode 3, divisor 65533 (odd), interrupts left off between calls", 65533UL, 1);
    case_cli("mode 3, divisor 65535 (odd), interrupts left off between calls", 65535UL, 1);
    case_cli_low("mode 3, divisor 11931 (odd), one call a period, interrupts off", 11931UL, 0);
    case_cli_low("mode 3, divisor 32767 (odd), one call a period, interrupts off", 32767UL, 0);
    case_cli_low("mode 3, divisor 65533 (odd), one call a period, interrupts off", 65533UL, 1);
    case_held("mode 3, divisor 65536, IRQ0 held off across calls at the reloads (a limit)");
    case_slower("mode 3, divisor 11932 written 23864", 11932UL, 1, 23864UL, 0);
    case_slower("mode 2, divisor 11932 written 23864", 11932UL, 0, 23864UL, 0);
    case_slower("mode 3, divisor 11932 written 11972", 11932UL, 1, 11972UL, 0);
    case_slower("mode 2, divisor 11932 written 11972", 11932UL, 0, 11972UL, 0);
    case_slower("mode 3, control word and 23864 after 11932", 11932UL, 1, 23864UL, 1);
    case_slower("mode 2, control word and 23864 after 11932", 11932UL, 0, 23864UL, 1);
    case_slower("mode 3, control word, a call, and 23864", 11932UL, 1, 23864UL, 2);
    case_slower("mode 2, control word, a call, and 23864", 11932UL, 0, 23864UL, 2);
    case_faster("mode 3, divisor 65536 written 32768", 65536UL, 1, 32768UL, 0);
    case_faster("mode 2, divisor 65536 written 11932", 65536UL, 0, 11932UL, 0);
    case_faster("mode 3, control word and 32768 after 65536", 65536UL, 1, 32768UL, 1);
    case_faster("mode 2, control word and 11932 after 65536", 65536UL, 0, 11932UL, 1);
    case_faster("mode 3, control word, a call, and 32768", 65536UL, 1, 32768UL, 2);
    case_mode("mode 3 written mode 2", 65536UL, 1);
    case_mode("mode 2 written mode 3", 65536UL, 0);
    setup("", 65536UL, 1, 0, 0.0);      /* the last case's failures reported */
    printf("pitmodel: %lu checks, %lu failures; %lu readings, %lu of them exact; %lu port accesses\n",
           checks, failures, readings_all, exact, accesses);
    return failures ? 1 : 0;
}
#endif
