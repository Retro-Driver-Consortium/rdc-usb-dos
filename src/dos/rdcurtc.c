/* rdcurtc.c - RDCUCORE.BIN: the real-time clock's cross-check of the PIT clock.

   Written new in rdc-usb-dos (design record 0002, section 4.22); not from
   WINUSB. On the PIT path only (a processor with no time stamp counter), the
   time registers of the MC146818-compatible clock are read at most once in
   30 s of T, from a call into the image (interrupts off), and T is judged
   against them over windows of at least 15 s of the real-time clock: three
   windows in a row ahead log a faster rate written to channel 0, which the
   PIT clock cannot see itself (section 4.20, rule 9). It reads, judges and
   logs; it changes neither T nor any use of the clock.

   The reading, one fixed sequence with no loop and no wait, every index
   written with bit 7 clear: register A (its divider bits, then its update in
   progress), register B (SET, binary, 24 hours), the seconds, minutes, hours
   and seconds again, register A again, and the index left at 0Dh, as every
   path of record 0004 leaves it; fifteen port accesses at most. Register C is
   never selected, port 71h never written, the date not read. Every reading
   leaves the NMI unmasked, whatever was set before (a limit, section 4.22);
   the switch /NORTCCHK turns the check off, and with it every
   access of ports 70h and 71h it would make.

   Built also for the build host with RDCU_RTC_MODEL defined, against the model
   of tests/dos-host/rtcmodel.c, which supplies the ports, the memory the look
   reads and the log. */
#ifdef RDCU_RTC_MODEL
#include "pitmodel.h"
#include "rtcmodel.h"
#else
#include "rdcucpu.h"
#include "rdcutest.h"
#define rtc_inb(p)      inb(p)
#define rtc_outb(p, v)  outb(p, v)
#define rtc_peek(lin)   (*(volatile u8 *)(lin))
#endif
#include "rdcupit.h"
#include "rdcurtc.h"

#define DUE_MS          30000UL     /* a reading due 30 s of T after the last made */
#define GRACE_MS        10000UL     /* the timer waits this long for an idle point */
#define DROP_MS         20000UL     /* and drops the reading this long after the grace */
#define LOOK_MAX        3u          /* deferrals by the look in a row; the fourth reads */
#define RESTART_MS      300000UL    /* a step of R beyond this: a new base */
#define RESTART_T_MS    3600000UL   /* dT beyond this: a new base (see restart below) */
#define STILL_MS        120000UL    /* R not moving over this much T: the clock taken as stopped */
#define WINDOW_S        15UL        /* a window ends at a step of R of this many seconds */
#define TOL_MS          2000UL      /* the tolerance: this, and the larger of dT and dR over 32 */
#define FAST_ROW        3u          /* windows ahead in a row: a faster rate (question 173) */
#define OFF_ROW         8u          /* unreadable, or not advancing, this many in a row: off */
#define HIGHEST_LIN     0xFFFFFUL   /* the first megabyte's last byte: the look reads nothing above it */

struct rdcu_rtc_stats rdcu_rtc;

/* Cleared by /NORTCCHK (rdcu_rtc_off; roadmap question 172): no reading, and
   no port access, for the rest of the load. */
static u32 wanted = 1;

static u32 armed;               /* started: t_last set */
static u32 stopped;             /* off, or a faster rate logged: until the next start */
static u32 t_last;              /* T, ms, when the last reading was made (or at the start) */
static u32 have_base, Tb, Rb;   /* the base pair */
static u32 ahead_n;             /* windows ahead in a row: 0 to FAST_ROW - 1 */
static u32 aT, aR;              /* the windows ahead before: their dT and dR summed */
static u32 looks;               /* deferrals by the look in a row */
static u32 bad_row, still_row;
static u32 said_fast, said_behind, said_off;    /* once a load */
static u32 last_r;

/* ---- the log ---- */

static void log2d(u32 v)
{
    char b[3];
    b[0] = (char)('0' + v / 10 % 10);
    b[1] = (char)('0' + v % 10);
    b[2] = 0;
    rdcu_log(b);
}

static void log_hms(u32 r)
{
    log2d(r / 3600);
    rdcu_log(":");
    log2d(r / 60 % 60);
    rdcu_log(":");
    log2d(r % 60);
}

/* ---- the reading ---- */

static u32 cmos(u32 idx)
{
    rtc_outb(0x70, idx);            /* bit 7 clear: the NMI unmasked (a limit) */
    return rtc_inb(0x71);
}

/* the index left at 0Dh, as record 0004 leaves it on every path */
static void cmos_leave(void)
{
    rtc_outb(0x70, 0x0D);
}

/* a register of the time in its format: BCD where binary is not set, each
   nibble 9 or less; 0xFFFFFFFF where unreadable */
static u32 field(u32 v, u32 bin)
{
    if (bin) return v;
    if ((v & 0x0F) > 9 || (v >> 4) > 9) return 0xFFFFFFFFUL;
    return (v >> 4) * 10 + (v & 0x0F);
}

/* the seconds since midnight, by the reading's own register B; 0xFFFFFFFF where
   unreadable. In 12-hour form the afternoon bit is taken off first. */
static u32 seconds_of(u32 b, u32 s, u32 m, u32 h)
{
    u32 bin = b & 4, h24 = b & 2, pm = 0;
    if (!h24) {
        pm = h & 0x80;
        h &= 0x7F;
    }
    s = field(s, bin);
    m = field(m, bin);
    h = field(h, bin);
    if (s > 59 || m > 59) return 0xFFFFFFFFUL;
    if (h24) {
        if (h > 23) return 0xFFFFFFFFUL;
    } else {
        if (h < 1 || h > 12) return 0xFFFFFFFFUL;
        if (h == 12) h = 0;
        if (pm) h += 12;
    }
    return h * 3600UL + m * 60UL + s;
}

#define RD_OK   0u
#define RD_UIP  1u
#define RD_SET  2u
#define RD_BAD  3u

/* one reading: R through r */
static u32 reading(u32 *r)
{
    u32 a, b, s1, m, h, s2, a2, v;
    a = cmos(0x0A);
    /* the divider first: a clock that answers FFh is unreadable, not updating */
    if ((a & 0x70) != 0x20) {
        cmos_leave();
        return RD_BAD;
    }
    if (a & 0x80) {
        cmos_leave();
        return RD_UIP;
    }
    b = cmos(0x0B);
    if (b & 0x80) {
        cmos_leave();
        return RD_SET;
    }
    s1 = cmos(0x00);
    m = cmos(0x02);
    h = cmos(0x04);
    s2 = cmos(0x00);
    a2 = cmos(0x0A);
    cmos_leave();
    if ((a2 & 0x80) || s1 != s2) return RD_UIP;
    v = seconds_of(b, s1, m, h);
    if (v == 0xFFFFFFFFUL) return RD_BAD;
    *r = v;
    return RD_OK;
}

/* ---- the look at the interrupted code (open point 25): a heuristic ---- */

/* a byte at seg:off, the offset wrapped within the segment as the processor
   wraps it */
static u32 seg_peek(u32 seg, u32 off, u32 *ok)
{
    u32 lin = (seg << 4) + (off & 0xFFFFUL);
    if (lin > HIGHEST_LIN) {
        *ok = 0;
        return 0;
    }
    return rtc_peek(lin);
}

/* 1 where the bytes around the interrupted CS:IP show a write of 70h just made
   or an access of 71h about to be made. do_poll's stack, from int08: the
   return into int08, then the interrupt's IP, CS and flags, the offsets
   wrapped within SS. Nothing is read above the first megabyte: an address
   above FFFFFh refers to the HMA or to wrapped low memory as the
   interrupted program's A20 had it, which the image cannot tell (a limit).
   The code's bytes are taken from CS x 16 + IP on, not wrapped within CS. */
static u32 look(u32 ss, u32 sp)
{
    u32 ip, cs, lin, i, ok = 1;
    u8 c[10];
    ip = seg_peek(ss, sp + 2, &ok) | (seg_peek(ss, sp + 3, &ok) << 8);
    cs = seg_peek(ss, sp + 4, &ok) | (seg_peek(ss, sp + 5, &ok) << 8);
    if (!ok) return 0;
    lin = (cs << 4) + ip;
    if (lin < 2 || lin + 7 > HIGHEST_LIN) return 0;
    for (i = 0; i < 10; i++) c[i] = rtc_peek(lin - 2 + i);
    if (c[0] == 0xE6 && c[1] == 0x70) return 1;             /* out 70h, al */
    for (i = 2; i < 10; i++) {
        if (i + 1 < 10 && (c[i] == 0xE4 || c[i] == 0xE6) && c[i + 1] == 0x71)
            return 1;                                       /* in al, 71h; out 71h, al */
        if (i + 2 < 10 && c[i] == 0xBA && c[i + 1] == 0x71 && c[i + 2] == 0x00)
            return 1;                                       /* mov dx, 71h */
    }
    return 0;
}

/* ---- the comparison ---- */

static void new_base(u32 T, u32 R)
{
    have_base = 1;
    Tb = T;
    Rb = R;
}

static void turn_off(const char *why)
{
    stopped = 1;
    rdcu_rtc.off++;
    if (!said_off) {
        said_off = 1;
        rdcu_log(why);
    }
}

static void judge(u32 T, u32 R)
{
    u32 dT, step, dR, big, tol;
    bad_row = 0;
    if (!have_base) {
        new_base(T, R);
        ahead_n = 0;
        rdcu_rtc.restarts++;
        return;
    }
    dT = T - Tb;
    step = (R + 86400UL - Rb) % 86400UL;
    dR = step * 1000UL;
    /* A step of R of more than 300 s restarts, as section 4.22 has it. dT is
       bounded at an hour of T, not 300 s: at a faster rate a window of 15 s
       of the real-time clock is r times as long in T (825 s at r = 55), and
       a step of R below 300 s cannot be a day's wrap unless T stood for most
       of a day. */
    if (dR > RESTART_MS || dT > RESTART_T_MS) {
        new_base(T, R);
        ahead_n = 0;
        still_row = 0;
        rdcu_rtc.restarts++;
        return;
    }
    if (step == 0 && dT >= STILL_MS) {
        new_base(T, R);
        ahead_n = 0;
        rdcu_rtc.still++;
        if (++still_row >= OFF_ROW)
            turn_off("dos: rtc: the real-time clock does not advance: the cross-check is off\n");
        return;
    }
    if (step == 0) return;              /* readable; not yet known to advance */
    still_row = 0;
    if (step < WINDOW_S) return;        /* readable and advancing; the window goes on */
    rdcu_rtc.windows++;
    big = dT > dR ? dT : dR;
    tol = TOL_MS + big / 32;
    if (dT > dR && dT - dR > tol) {
        rdcu_rtc.ahead++;
        if (ahead_n + 1 >= FAST_ROW) {
            rdcu_rtc.fast++;
            stopped = 1;
            if (!said_fast) {
                said_fast = 1;
                rdcu_log("dos: rtc: the PIT clock ran ahead of the real-time clock, ");
                rdcu_logu(aT + dT);
                rdcu_log(" ms against ");
                rdcu_logu(aR + dR);
                rdcu_log(" ms over three windows at ");
                log_hms(R);
                rdcu_log(" (channel 0 faster than measured?): the clock goes on as measured\n");
            }
        } else {
            if (!ahead_n) aT = aR = 0;
            ahead_n++;
            aT += dT;
            aR += dR;
        }
    } else if (dR > dT && dR - dT > tol) {
        rdcu_rtc.behind++;
        ahead_n = 0;
        if (!said_behind) {
            said_behind = 1;
            rdcu_log("dos: rtc: the PIT clock fell behind the real-time clock, ");
            rdcu_logu(dT);
            rdcu_log(" ms against ");
            rdcu_logu(dR);
            rdcu_log(" ms at ");
            log_hms(R);
            rdcu_log(" (IRQ0 held off or lost, or the time set forward)\n");
        }
    } else {
        ahead_n = 0;
    }
    new_base(T, R);
}

/* ---- the entries ---- */

void rdcu_rtc_start(void)
{
    armed = 0;
}

static void attempt(u32 from, u32 ss, u32 sp, u32 now)
{
    u32 r = 0, how;
    if (from == RDCU_FROM_TIMER) {
        if (look(ss, sp)) {
            if (looks < LOOK_MAX) {
                looks++;
                rdcu_rtc.peeked++;
                return;
            }
            rdcu_rtc.forced++;
        }
    }
    how = reading(&r);
    if (how == RD_UIP) {
        rdcu_rtc.uip++;
        return;
    }
    if (how == RD_SET) {
        rdcu_rtc.set++;
        return;
    }
    if (how == RD_BAD) {
        rdcu_rtc.bad++;
        ahead_n = 0;
        if (++bad_row >= OFF_ROW) turn_off("dos: rtc: no real-time clock read: the cross-check is off\n");
        return;
    }
    looks = 0;
    t_last = now;
    last_r = r;
    rdcu_rtc.reads++;
    if (from == RDCU_FROM_IDLE) rdcu_rtc.idle_reads++;
    judge(rdcu_pit_ms(), r);
}

void rdcu_rtc_off(void)
{
    wanted = 0;
    rdcu_log("dos: rtc: /NORTCCHK: the real-time clock cross-check is off: ports 70h and 71h are not read for it\n");
}

void rdcu_rtc_poll(u32 from, u32 ss, u32 sp)
{
    u32 c0, now, late;
    if (!wanted) return;
    c0 = rdcu_pit_clk();
    now = rdcu_pit_ms();
    if (!armed) {
        /* the start: the first reading due 30 s of T on, a new base */
        armed = 1;
        stopped = 0;
        have_base = 0;
        ahead_n = 0;
        looks = 0;
        bad_row = still_row = 0;
        t_last = now;
        return;
    }
    if (stopped || from == RDCU_FROM_RTC) return;
    late = now - t_last;
    if (late < DUE_MS) return;
    late -= DUE_MS;
    if (late >= GRACE_MS + DROP_MS) {
        /* not made in time, whatever the reason: dropped, the history cleared */
        rdcu_rtc.dropped++;
        ahead_n = 0;
        looks = 0;
        t_last = now;
    } else if (from == RDCU_FROM_IDLE || late >= GRACE_MS) {
        attempt(from, ss, sp, now);
    }
    c0 = rdcu_pit_clk() - c0;
    if (c0 > rdcu_rtc.clk_max) rdcu_rtc.clk_max = c0;
}

#ifdef RDCU_RTC_MODEL
u32 rdcu_rtc_due(void)
{
    return stopped || !wanted ? t_last + 0x40000000UL : t_last + DUE_MS;
}

u32 rdcu_rtc_last_r(void)
{
    return last_r;
}

/* a fresh load: every static of this file as the loader leaves it */
void rdcu_rtc_reset(void)
{
    struct rdcu_rtc_stats z = { 0 };
    rdcu_rtc = z;
    wanted = 1;
    armed = stopped = 0;
    t_last = have_base = Tb = Rb = ahead_n = aT = aR = looks = 0;
    bad_row = still_row = said_fast = said_behind = said_off = last_r = 0;
}
#endif
