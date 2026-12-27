/* rtcmodel.c - the real-time clock's cross-check of src/dos/rdcurtc.c run
   against a model of the MC146818 beside the model of PIT channel 0 and the
   PIC of pitmodel.c, on the build host.

   Written new in rdc-usb-dos (design record 0002, section 4.22, "How it will
   be tested"; roadmap task 12.5); test code, not a driver of this project.
   Built by scripts\build.ps1 -Target src with Open Watcom 2 as a console
   program for the build host, with rdcupit.c and rdcurtc.c compiled beside it
   with RDCU_PIT_MODEL and RDCU_RTC_MODEL defined, and run; a failure stops
   the build. pitmodel.c is included whole for its model of the 8254 and the
   PIC (its checks and cases are left out by RDCU_RTC_MODEL), so that T is the
   PIT clock's own, as rdcupit.c gives it, with another program writing
   channel 0 as the data sheet has it.

   The real-time clock: its time of day the model's clocks (1,193,182 Hz) from
   a chosen second and phase, at its own rate (a drift of up to 200 parts a
   million either way); bit 7 of register A set for the 244 us before each
   update and through the update's 1,984 us, the time registers undefined
   during the update itself (the model gives the old time, which only bit 7
   of register A tells from a good reading); register B's binary or BCD and 12- or
   24-hour forms, the SET bit (updates held, the registers frozen); a clock
   that answers FFh; an oscillator that stops with its time kept and starts
   again; the time set forward or back. The image's port accesses can be held
   for a chosen time before any one of them while the model's clocks run on
   (an emulator's pause, an NMI, a system management interrupt).

   The port handler takes ports 70h and 71h from rdcurtc.c and checks at every
   access: bit 7 of every index written clear, interrupts off, register C
   never selected, port 71h never written, an index written before each read,
   at most fifteen accesses in a call, and the index left at 0Dh at the end of
   each call that made one. Another program's accesses (a resident program on
   INT 28h ahead of this driver, a program masking the NMI) are modelled
   apart, and a read of 71h that returns another register than the one that
   program selected is counted as the limit's case. The look at the
   interrupted code reads the model's first megabyte, and every byte
   it reads is checked to be the interrupt frame's or the ten bytes around
   CS:IP, and never above FFFFFh.

   The calls: the timer's at the IRQ0s the shell's hook sees, an idle point's
   every 10 ms where the case has them. Where nothing can be due for more than
   300 ms of T, the model makes one call in a stretch instead of one at every
   tick, which the PIT clock bridges by the shell's count of IRQ0s as it
   does between any two calls. */
#include <math.h>
#include <time.h>
#include "pitmodel.c"
#include "rtcmodel.h"
#include "../../src/dos/rdcurtc.h"

#define HZ              1193182.0
#define SEC(x)          ((u64)((x) * HZ))
#define CAD_TIMER       0               /* the timer only: a program calling neither DOS nor the BIOS */
#define CAD_IDLE        1               /* idle points too, every 10 ms */
#define TOP_1M          0xFFFFFUL       /* the look reads nothing above the first megabyte */

static u32 failures, checks, case_failures;
static const char *cname;

static void fail(const char *what, double want, double got)
{
    if (failures < 40) printf("FAIL %s: %s: want %.0f, got %.0f (t %.3f s)\n", cname, what, want, got, (double)t / HZ);
    failures++;
}

static void expect(int ok, const char *what, double want, double got)
{
    checks++;
    if (!ok) fail(what, want, got);
}

/* ---- the log, read line by line ---- */
static char line[512];
static u32 line_n;
static u32 log_fast, log_behind, log_none, log_still, log_other, log_switch;
static int shown_kind[6];

static void line_end(void)
{
    int k;
    line[line_n] = 0;
    if (strstr(line, "dos: rtc: the PIT clock ran ahead")) k = 0, log_fast++;
    else if (strstr(line, "dos: rtc: the PIT clock fell behind")) k = 1, log_behind++;
    else if (strstr(line, "dos: rtc: no real-time clock read")) k = 2, log_none++;
    else if (strstr(line, "dos: rtc: the real-time clock does not advance")) k = 3, log_still++;
    else if (strstr(line, "dos: rtc: /NORTCCHK: the real-time clock cross-check is off")) k = 4, log_switch++;
    else if (strstr(line, "dos: rtc:")) k = 5, log_other++;
    else k = -1;                /* the PIT clock's own lines */
    if (k >= 0 && !shown_kind[k]) {
        shown_kind[k] = 1;
        printf("rtcmodel: a line as logged (%s): %s", cname, line);
    }
    line_n = 0;
}

void rdcu_log(const char *s)
{
    for (; *s; s++) {
        if (line_n < sizeof(line) - 2) line[line_n++] = *s;
        if (*s == '\n') line_end();
    }
}

void rdcu_logu(u32 v)
{
    char b[16];
    sprintf(b, "%lu", v);
    rdcu_log(b);
}

/* ---- the MC146818 ---- */
static int rtc_none;            /* no clock: every read FFh */
static int rtc_run;             /* the oscillator runs */
static int rtc_bin, rtc_24;     /* register B's DM and 24/12 */
static int rtc_set;             /* register B's SET: updates held, the registers frozen */
static double rtc_e0;           /* the clock's seconds since a midnight, at rtc_t0 */
static u64 rtc_t0;
static double rtc_drift;        /* its rate apart from the model's: +100e-6 runs fast */
static u32 rtc_frozen;          /* the seconds shown while SET */
static u32 rtc_div;             /* register A's divider bits (6 to 4) */
static u32 idx;                 /* the index register as last written, bit 7 the NMI mask */

static double rtc_e(void)
{
    return rtc_run ? rtc_e0 + (double)(t - rtc_t0) / HZ * (1.0 + rtc_drift) : rtc_e0;
}

static void rtc_settime(double e)
{
    rtc_e0 = e;
    rtc_t0 = t;
}

static void rtc_stop(void)
{
    rtc_e0 = rtc_e();
    rtc_run = 0;
}

static void rtc_go(void)
{
    rtc_t0 = t;
    rtc_run = 1;
}

/* the seconds since midnight the time registers show; in_upd during the update
   itself (the registers unreadable), uip as register A's bit 7 */
static u32 shown(int *in_upd, int *uip)
{
    double e = rtc_e(), k = floor(e), f = e - k;
    if (rtc_set) {
        *in_upd = *uip = 0;
        return rtc_frozen;
    }
    *in_upd = f < 1984e-6;
    *uip = *in_upd || f >= 1.0 - 244e-6;
    return (u32)((u64)k % 86400ULL);
}

static u32 enc(u32 v)
{
    return rtc_bin ? v : ((v / 10) << 4) | (v % 10);
}

static int rd_have_s1, rd_garbage, rd_first_a, rd_first_uip;
static int rd_have_t, rd_torn;  /* a time register read; the time shown changed between two */
static u32 rd_s1, rd_t;

static u32 reg(u32 r)
{
    int in_upd, uip;
    u32 s = shown(&in_upd, &uip), h;
    if (rtc_none) return 0xFF;
    switch (r) {
    case 0x00:
    case 0x02:
    case 0x04:
        if (in_upd) {
            /* undefined during the update by the data sheet; the old time here,
               the case only register A's bit 7 tells */
            rd_garbage = 1;
            s = (s + 86399UL) % 86400UL;
        }
        if (r == 0 && !rd_have_s1) {
            rd_have_s1 = 1;
            rd_s1 = s;
        }
        if (!rd_have_t) {
            rd_have_t = 1;
            rd_t = s;
        } else if (s != rd_t) {
            rd_torn = 1;
        }
        if (r == 0) return enc(s % 60);
        if (r == 2) return enc(s / 60 % 60);
        h = s / 3600;
        if (rtc_24) return enc(h);
        return enc(h % 12 ? h % 12 : 12) | (h >= 12 ? 0x80 : 0);
    case 0x0A:
        if (!rd_first_a) {
            rd_first_a = 1;
            rd_first_uip = uip;
        }
        return (uip ? 0x80 : 0) | rtc_div | 0x06;
    case 0x0B:
        return (rtc_set ? 0x80 : 0) | (rtc_bin ? 4 : 0) | (rtc_24 ? 2 : 0);
    case 0x0D:
        return 0x80;
    }
    return 0;
}

/* ---- the image's accesses ---- */
static int in_call, pending;
static u32 acc, pause_at, acc_all;   /* acc_all: every CMOS access of the image */
static u64 pause_len;

static void access_time(void)
{
    if (!in_call) fail("a CMOS access only inside a call", 0, 1);
    if (ints_on) fail("interrupts off at every CMOS access", 0, 1);
    acc++;
    acc_all++;
    if (acc > 15) fail("at most fifteen CMOS accesses in a call", 15, acc);
    if (acc == pause_at) advance(pause_len);
    advance(1 + rnd() % 3);
}

void rtc_outb(u32 port, u32 v)
{
    access_time();
    checks++;
    if (port != 0x70) {
        fail("port 71h never written, no other port written", 0x70, port);
        return;
    }
    if (v & 0x80) fail("bit 7 of every index written clear", 0, v);
    if ((v & 0x7F) == 0x0C) fail("register C never selected", 0, v);
    idx = v;
    pending = 1;
}

u32 rtc_inb(u32 port)
{
    access_time();
    checks++;
    if (port != 0x71) {
        fail("only port 71h read", 0x71, port);
        return 0xFF;
    }
    if (!pending) fail("an index written before each read of 71h", 1, 0);
    pending = 0;
    return reg(idx & 0x7F);
}

/* ---- another program's accesses ---- */
static u32 prog_idx, clobbered, prog_reads;

static void prog_out70(u32 v)
{
    idx = v;
    prog_idx = v & 0x7F;
}

static u32 prog_in71(void)
{
    prog_reads++;
    if ((idx & 0x7F) != prog_idx) clobbered++;  /* the limit's case: another register read */
    return reg(idx & 0x7F);
}

/* ---- the first megabyte and the HMA, for the look ---- */
static u8 mem[0x110000UL];
static u32 f_ss, f_sp, f_code;
static int look_allowed;
static u32 peeks;

u8 rtc_peek(u32 lin)
{
    u32 i, in_frame = 0;
    peeks++;
    if (lin > TOP_1M) {
        fail("the look reads nothing above the first megabyte", TOP_1M, lin);
        return 0;
    }
    if (!in_call || !look_allowed) fail("the look only from the timer", 0, lin);
    for (i = 0; i < 6; i++)             /* the frame's bytes, wrapped within SS */
        if (lin == (f_ss << 4) + ((f_sp + i) & 0xFFFFUL)) in_frame = 1;
    if (!in_frame && !(lin + 2 >= f_code && lin <= f_code + 7))
        fail("the look reads only the frame and the ten bytes around CS:IP", f_code, lin);
    return mem[lin];
}

/* the interrupt frame on do_poll's stack: the return into int08, IP, CS, flags,
   the offsets wrapped within SS as the processor wraps them */
static void frame(u32 ss, u32 sp, u32 cs, u32 ip)
{
    u32 i;
    u8 b[6];
    f_ss = ss;
    f_sp = sp;
    f_code = (cs << 4) + ip;
    b[0] = 0x34;
    b[1] = 0x12;
    b[2] = (u8)ip;
    b[3] = (u8)(ip >> 8);
    b[4] = (u8)cs;
    b[5] = (u8)(cs >> 8);
    for (i = 0; i < 6; i++)
        if ((ss << 4) + ((sp + i) & 0xFFFFUL) < sizeof(mem)) mem[(ss << 4) + ((sp + i) & 0xFFFFUL)] = b[i];
}

static void code_at(s32 off, const u8 *b, int n)
{
    int i;
    for (i = 0; i < n; i++) mem[f_code + off + i] = b[i];
}

static void code_clear(void)
{
    s32 i;
    for (i = -16; i < 24; i++)
        if (f_code + i < sizeof(mem)) mem[f_code + i] = 0x90;
}

/* ---- the calls ---- */
static u32 T_seen;              /* T at the last call, ms */
static int detected;
static u64 t_detect;
static u32 w_detect;
static u64 t_read, t_read_prev; /* when the last two readings were made */
static u32 T_read;              /* T at the last reading made */
static int strict;              /* each reading made checked against the registers */
static u32 calls, wrong_r, acc_calls;
static int cad, fine_all;
static u64 idle_clk = (u64)(0.010 * HZ), next_idle, idle_from;
static double rmax;
static int tsr28;               /* a resident program on INT 28h ahead of this driver, mid-access */
static u32 last_from;
static int trace_reads;          /* RTCMODEL_READS set: each reading made printed */

static void icall(u32 from)
{
    u32 reads0 = rdcu_rtc.reads;
    ints_on = 0;
    rdcu_pit_enter();
    in_call = 1;
    acc = 0;
    pending = 0;
    rd_have_s1 = rd_garbage = rd_first_a = rd_first_uip = rd_have_t = rd_torn = 0;
    look_allowed = from == RDCU_FROM_TIMER;
    last_from = from;
    rdcu_rtc_poll(from, f_ss, f_sp);
    T_seen = rdcu_pit_ms();
    in_call = 0;
    rdcu_pit_leave();
    sti();
    calls++;
    if (acc) {
        acc_calls++;
        checks++;
        if ((idx & 0x7F) != 0x0D) fail("the index left at 0Dh at the end of each call", 0x0D, idx);
        if (pending && (idx & 0x7F) != 0x0D) fail("every index but the last read", 0, idx);
    }
    if (from == RDCU_FROM_RTC && acc) fail("no CMOS access from the RTC's interrupt", 0, acc);
    if (rdcu_rtc.reads != reads0) {
        int in_upd, uip;
        t_read_prev = t_read;
        t_read = t;
        T_read = T_seen;
        if (trace_reads)
            printf("rtcmodel: read: t %.3f s, T %lu ms, R %lu, from %lu, windows %lu, ahead %lu, behind %lu, restarts %lu\n",
                   (double)t / HZ, T_seen, rdcu_rtc_last_r(), from, rdcu_rtc.windows, rdcu_rtc.ahead, rdcu_rtc.behind,
                   rdcu_rtc.restarts);
        checks++;
        if (rd_first_uip) fail("no reading made where register A showed an update", 0, 1);
        if (strict) {
            checks++;
            if (rd_garbage) fail("no reading made of registers in their update", 0, 1);
            if (rd_torn) fail("no reading made of registers that showed two times", 0, 1);
            if (rdcu_rtc_last_r() != rd_s1) fail("R as the clock showed it", rd_s1, rdcu_rtc_last_r());
        } else if (!rtc_none && rdcu_rtc_last_r() != shown(&in_upd, &uip)) {
            wrong_r++;
        }
    }
    if (!detected && rdcu_rtc.fast) {
        detected = 1;
        t_detect = t;
        w_detect = rdcu_rtc.windows;
    }
}

/* to the next IRQ0 the shell's hook sees, at most to end; 1 where it came */
static int wait_hook(u64 end)
{
    for (;;) {
        u32 n0 = N;
        u64 te;
        if (next_edge == ~0ULL) {
            advance(2);
            continue;
        }
        te = next_edge + 30;
        if (te > end) {
            if (end > t) advance(end - t);
            return 0;
        }
        advance(te - t);
        if (N != n0) return 1;
    }
}

static void sim(double secs)
{
    u64 end = t + SEC(secs);
    if (next_idle < t) next_idle = t + idle_clk;
    while (t < end) {
        u32 target = rdcu_rtc_due() + (cad == CAD_TIMER ? 10000UL : 0);
        s32 left = (s32)(target - T_seen);
        u64 te;
        if (!fine_all && left > 300) {
            u64 sk = SEC(((double)left - 200.0) / rmax / 1000.0);
            if (sk > (end - t) / 2) sk = (end - t) / 2;    /* a call inside the stretch still */
            advance(sk);
            if (wait_hook(end)) icall(RDCU_FROM_TIMER);
            continue;
        }
        te = next_edge == ~0ULL ? t + 2 : next_edge + 30;
        if (cad == CAD_IDLE && next_idle < te) {
            if (next_idle >= end) {
                advance(end - t);
                break;
            }
            if (next_idle > t) advance(next_idle - t);
            next_idle = t + idle_clk;
            if (t >= idle_from) {
                if (tsr28) prog_out70(0x0B);    /* the program's write of 70h, then INT 28h chained down */
                icall(RDCU_FROM_IDLE);
                if (tsr28) prog_in71();         /* its read of 71h after the chain returns */
            }
            continue;
        }
        if (wait_hook(end)) icall(RDCU_FROM_TIMER);
    }
}

/* until the next reading is due by T, before the timer's grace ends */
static void to_due(void)
{
    int c = cad, n = 0;
    cad = CAD_TIMER;
    while ((s32)(T_seen - rdcu_rtc_due()) < 0 && n++ < 2400) sim(0.25);
    expect(n <= 2400, "a reading due within 10 minutes", 2400, n);
    cad = c;
}

static void sim_reads(u32 n, double max_s)
{
    double s = 0;
    while (rdcu_rtc.reads < n && s < max_s) {
        sim(5.0);
        s += 5.0;
    }
}

static void report_case(void)
{
    if (getenv("RTCMODEL_TRACE") && cname) printf("rtcmodel: trace: %s done at %lu calls, %lu port accesses, %.2f s\n", cname, calls, accesses, (double)clock() / CLOCKS_PER_SEC),
        printf("rtcmodel: trace:   reads %lu idle %lu uip %lu set %lu bad %lu still %lu peeked %lu forced %lu dropped %lu restarts %lu windows %lu ahead %lu behind %lu fast %lu off %lu\n", rdcu_rtc.reads, rdcu_rtc.idle_reads, rdcu_rtc.uip, rdcu_rtc.set, rdcu_rtc.bad, rdcu_rtc.still, rdcu_rtc.peeked, rdcu_rtc.forced, rdcu_rtc.dropped, rdcu_rtc.restarts, rdcu_rtc.windows, rdcu_rtc.ahead, rdcu_rtc.behind, rdcu_rtc.fast, rdcu_rtc.off);
    fflush(stdout);
    if (cname && failures != case_failures)
        printf("rtcmodel: %s: %lu failures\n", cname, failures - case_failures);
    case_failures = failures;
}

/* a fresh load: channel 0 at d in mode 3 or 2 measured at INIT, the clock at
   start seconds since midnight in format fmt (bit 0 binary, bit 1 24 hours) */
static void setup(const char *name, u32 d, int m3, int fmt, double start, double drift)
{
    u32 r;
    report_case();
    cname = name;
    MD = d;
    Mm3 = m3;
    t = 777777ULL + (u64)(rnd() % 50000);
    ph_start = t - t % d;
    ph = 0;
    ph_end = ph_start + ph_len(0);
    if (ph_end <= t) {
        ph = 1;
        ph_start = ph_end;
        ph_end = ph_start + ph_len(1);
    }
    pend = 0;
    null_count = 0;
    upd_next();
    ints_on = 0;
    irr = isr = ahead = 0;
    nshows = 0;
    late_max = late_fixed = 0;
    pass_every = pass_n = 0;
    N = 1000;
    memset(&rdcu_pit, 0, sizeof(rdcu_pit));
    in_init = 1;
    r = rdcu_pit_init(&N);
    in_init = 0;
    if (r) fail("the PIT clock's init", 0, r);
    rdcu_pit_leave();
    sti();
    rtc_none = rtc_set = 0;
    rtc_run = 1;
    rtc_bin = fmt & 1;
    rtc_24 = (fmt >> 1) & 1;
    rtc_div = 0x20;
    rtc_drift = drift;
    rtc_settime(start);
    idx = 0x0D;
    prog_idx = 0;
    clobbered = prog_reads = 0;
    tsr28 = 0;
    rdcu_rtc_reset();
    rdcu_rtc_start();
    detected = 0;
    t_read = t_read_prev = 0;
    T_seen = 0;
    strict = 1;
    pause_at = 0;
    cad = CAD_IDLE;
    fine_all = 0;
    rmax = 1.1;
    idle_from = 0;
    next_idle = t + idle_clk;
    wrong_r = 0;
    log_fast = log_behind = log_none = log_still = log_other = log_switch = 0;
    code_clear();
    frame(0x2000, 0x0100, 0x3000, 0x0100);
    code_clear();
    icall(RDCU_FROM_TIMER);     /* the first call after INIT: the start */
}

/* the rate written by another program between calls: a count alone, or a
   control word and the count 40 clocks later */
static void change(u32 d2, int m3, int cw)
{
    if (cw) {
        write_cw(m3);
        advance(40);
    }
    write_count(d2);
    rmax = 65536.0 / (double)d2 * 1.1;
}

/* the log once a load, and in step with the counts */
static void log_once(void)
{
    expect(log_fast == (rdcu_rtc.fast ? 1u : 0u), "the faster rate logged once a load", rdcu_rtc.fast ? 1 : 0, log_fast);
    expect(log_behind == (rdcu_rtc.behind ? 1u : 0u), "behind logged once a load", rdcu_rtc.behind ? 1 : 0, log_behind);
    expect(log_none + log_still == (rdcu_rtc.off ? 1u : 0u), "off logged once a load", rdcu_rtc.off ? 1 : 0,
           log_none + log_still);
    expect(log_other == 0 && log_switch == 0, "no other line of the check's", 0, log_other + log_switch);
}

static const char *fmt_name[4] = { "BCD, 12 hours", "binary, 12 hours", "BCD, 24 hours", "binary, 24 hours" };

/* ---- the cases ---- */

/* no change: nothing detected, nothing ahead or behind, the clock read */
static void case_quiet(const char *what, u32 d, int m3, int c, double drift, int fmt, double secs, int fine)
{
    static char name[160];
    double per;
    sprintf(name, "no change for %.0f s, %s, %s, drift %+.0f ppm, %s%s", secs, what,
            c == CAD_IDLE ? "idle points" : "the timer", drift * 1e6, fmt_name[fmt], fine ? ", every tick" : "");
    setup(name, d, m3, fmt, 9 * 3600.0 + 17.3, drift);
    cad = c;
    fine_all = fine;
    sim(secs);
    per = c == CAD_IDLE ? 31.0 : 41.0;
    expect(rdcu_rtc.fast == 0 && rdcu_rtc.ahead == 0 && rdcu_rtc.behind == 0, "nothing ahead or behind", 0,
           rdcu_rtc.fast + rdcu_rtc.ahead + rdcu_rtc.behind);
    expect(rdcu_rtc.off == 0 && rdcu_rtc.still == 0 && rdcu_rtc.bad == 0, "the clock read", 0,
           rdcu_rtc.off + rdcu_rtc.still + rdcu_rtc.bad);
    expect(rdcu_rtc.restarts == 1, "one restart, the start", 1, rdcu_rtc.restarts);
    expect(rdcu_rtc.dropped == 0 && rdcu_rtc.peeked == 0, "nothing dropped or peeked", 0,
           rdcu_rtc.dropped + rdcu_rtc.peeked);
    expect((double)rdcu_rtc.windows >= secs / per - 3.0, "a window a reading", secs / per - 3.0, rdcu_rtc.windows);
    expect(c == CAD_IDLE ? rdcu_rtc.idle_reads == rdcu_rtc.reads : rdcu_rtc.idle_reads == 0,
           "read from the idle points where they come, else the timer", rdcu_rtc.reads, rdcu_rtc.idle_reads);
    log_once();
}

/* a faster rate written: detected within four windows of the change (the one
   that holds it and three wholly after it) */
static void case_change(const char *name, int m3, u32 d2, int cw, int c)
{
    u32 w0;
    u64 t0;
    setup(name, 65536UL, m3, 2, 13 * 3600.0 + 0.37, 0.0);
    cad = c;
    sim_reads(3, 300.0);
    sim(11.0);
    w0 = rdcu_rtc.windows;
    t0 = t;
    change(d2, m3, cw);
    sim(400.0);
    expect(detected, "a faster rate detected", 1, detected);
    expect(detected && w_detect - w0 <= 4, "within four windows of the change", 4, w_detect - w0);
    expect(rdcu_rtc.behind == 0, "nothing behind", 0, rdcu_rtc.behind);
    log_once();
    printf("rtcmodel: %s: %s, the windows from the change %lu, %.1f s\n", name, detected ? "detected" : "NOT detected",
           w_detect - w0, detected ? (double)(t_detect - t0) / HZ : 0.0);
}

/* the sweep: r = D / D' from 1.00 to 1.30 and five larger, ten phases of the
   real-time clock's second, the change at eight points of a window, each
   cadence */
#define NR 36
static double sweep_r[NR];
static u32 sw_det[2][NR], sw_wmax[2][NR];
static double sw_lat[2][NR];

static void sweep(int c)
{
    static char name[96];
    int i, p, k;
    for (i = 0; i < NR; i++) {
        double r = sweep_r[i];
        u32 d2 = r >= 54.0 ? 1193UL : (u32)(65536.0 / r + 0.5);
        for (p = 0; p < 10; p++)
            for (k = 0; k < 8; k++) {
                u32 w0;
                u64 t0, L;
                int m3 = (p + k) & 1;
                double drift = (double)((p * 37 + k * 11) % 401 - 200) * 1e-6;
                sprintf(name, "the sweep, r %.2f, %s", r, c == CAD_IDLE ? "idle points" : "the timer");
                setup(name, 65536UL, m3, p & 3, 14 * 3600.0 + 600.0 + p / 10.0, drift);
                cad = c;
                sim_reads(3, 300.0);
                L = t_read - t_read_prev;
                sim((double)L * k / 8.0 / HZ);
                w0 = rdcu_rtc.windows;
                t0 = t;
                if (d2 != 65536UL) change(d2, m3, 0);
                while (!detected && rdcu_rtc.windows - w0 < 12 && (double)(t - t0) / HZ < 900.0) sim(5.0);
                checks++;
                if (detected) {
                    double lat = (double)(t_detect - t0) / HZ;
                    sw_det[c][i]++;
                    if (w_detect - w0 > sw_wmax[c][i]) sw_wmax[c][i] = w_detect - w0;
                    if (lat > sw_lat[c][i]) sw_lat[c][i] = lat;
                }
                /* with three windows ahead in a row (question 173): detected at
                   1.12 and above within four windows of the change, never at
                   1.07 and below; the record's table is this one's */
                if (r >= 1.115) {
                    expect(detected, "detected at r 1.12 and above", 1, detected);
                    expect(!detected || w_detect - w0 <= 4, "within four windows of the change", 4, w_detect - w0);
                }
                if (r <= 1.075) expect(!detected, "never detected at r 1.07 and below", 0, detected);
                expect(rdcu_rtc.behind == 0, "nothing behind", 0, rdcu_rtc.behind);
                log_once();
            }
    }
}

/* the clock set while the check runs */
static void case_set(const char *name, double delta, double at, int fmt)
{
    u64 L;
    u32 r0, w0;
    setup(name, 65536UL, 1, fmt, 16 * 3600.0 + 1234.6, 30e-6);
    sim_reads(3, 300.0);
    L = t_read - t_read_prev;
    sim((double)L * at / HZ);
    r0 = rdcu_rtc.restarts;
    w0 = rdcu_rtc.windows;
    rtc_settime(rtc_e() + delta);
    sim(300.0);
    expect(rdcu_rtc.fast == 0, "no faster rate detected", 0, rdcu_rtc.fast);
    if (delta > 30 && delta < 300) expect(rdcu_rtc.behind == 1, "behind once", 1, rdcu_rtc.behind);
    else expect(rdcu_rtc.behind == 0, "nothing behind", 0, rdcu_rtc.behind);
    if (delta < 0 && delta > -30) expect(rdcu_rtc.ahead == 1, "one window ahead", 1, rdcu_rtc.ahead);
    if (delta > 300 || delta < -300) expect(rdcu_rtc.restarts == r0 + 1, "a restart", r0 + 1, rdcu_rtc.restarts);
    expect(rdcu_rtc.windows > w0 + 4, "windows judged after", w0 + 5, rdcu_rtc.windows);
    log_once();
}

/* midnight and noon crossed in each form */
static void case_midnight(const char *name, double start, int fmt, int c)
{
    setup(name, 65536UL, 0, fmt, start, -150e-6);
    cad = c;
    sim(400.0);
    expect(rdcu_rtc.fast == 0 && rdcu_rtc.ahead == 0 && rdcu_rtc.behind == 0, "nothing ahead or behind", 0,
           rdcu_rtc.fast + rdcu_rtc.ahead + rdcu_rtc.behind);
    expect(rdcu_rtc.restarts == 1 && rdcu_rtc.bad == 0, "one restart, nothing unreadable", 1,
           rdcu_rtc.restarts + rdcu_rtc.bad);
    expect(rdcu_rtc.windows >= 8, "the windows judged", 8, rdcu_rtc.windows);
    log_once();
}

/* a reading begun at each part of the update, 50 us apart from 300 us before
   the second to 2.45 ms after it */
static void case_update(int fmt)
{
    static char name[96];
    int i, k;
    u32 made_first = 0, deferred_first = 0;
    sprintf(name, "a reading at each part of the update, %s", fmt_name[fmt]);
    setup(name, 65536UL, 1, fmt, 7 * 3600.0 + 59 * 60.0 + 3.5, 80e-6);
    sim_reads(2, 200.0);
    for (i = 0; i < 56; i++) {
        double e, f, want = -300e-6 + i * 50e-6, dt;
        u32 u0;
        to_due();
        e = rtc_e();
        f = e - floor(e);
        dt = want - f;
        while (dt < 0.002) dt += 1.0;
        advance(SEC(dt / (1.0 + rtc_drift)) - 24);
        u0 = rdcu_rtc.uip;
        k = 0;
        icall(RDCU_FROM_IDLE);
        if (rdcu_rtc.uip != u0) deferred_first++;
        else made_first++;
        while (rdcu_rtc.uip != u0 && (s32)(T_seen - rdcu_rtc_due()) >= 0 && k++ < 20) {
            advance(SEC(0.003));
            icall(RDCU_FROM_IDLE);
        }
        expect((s32)(T_seen - rdcu_rtc_due()) < 0, "the next made after an update", 1, 0);
    }
    expect(deferred_first > 0 && made_first > 0, "some deferred, some made", 1, deferred_first);
    printf("rtcmodel: %s: %lu readings begun in an update deferred, %lu made at once\n", name, deferred_first,
           made_first);
    /* the SET bit: deferred, the next made */
    to_due();
    rtc_frozen = shown(&i, &k);
    rtc_set = 1;
    k = (int)rdcu_rtc.set;
    icall(RDCU_FROM_IDLE);
    expect(rdcu_rtc.set == (u32)k + 1, "deferred by SET", k + 1, rdcu_rtc.set);
    rtc_set = 0;
    advance(SEC(0.01));
    k = (int)rdcu_rtc.reads;
    icall(RDCU_FROM_IDLE);
    expect(rdcu_rtc.reads == (u32)k + 1, "the next made", k + 1, rdcu_rtc.reads);
    expect(rdcu_rtc.fast == 0 && rdcu_rtc.ahead == 0 && rdcu_rtc.behind == 0, "nothing judged wrong", 0,
           rdcu_rtc.fast + rdcu_rtc.ahead + rdcu_rtc.behind);
    log_once();
}

/* held in SET for 10 minutes: readings dropped, nothing judged */
static void case_set_held(void)
{
    int a, b;
    u32 w0, r0;
    setup("held in SET for 10 minutes", 65536UL, 1, 2, 10 * 3600.0 + 0.5, 0.0);
    sim_reads(3, 300.0);
    w0 = rdcu_rtc.windows;
    rtc_frozen = shown(&a, &b);
    rtc_set = 1;
    sim(600.0);
    expect(rdcu_rtc.windows == w0, "nothing judged while held", w0, rdcu_rtc.windows);
    expect(rdcu_rtc.dropped >= 8, "readings dropped", 8, rdcu_rtc.dropped);
    expect(rdcu_rtc.set > 0, "deferred by SET", 1, rdcu_rtc.set);
    rtc_set = 0;
    r0 = rdcu_rtc.restarts;
    sim(200.0);
    expect(rdcu_rtc.restarts == r0 + 1, "a restart after it", r0 + 1, rdcu_rtc.restarts);
    expect(rdcu_rtc.fast == 0 && rdcu_rtc.ahead == 0 && rdcu_rtc.behind == 0, "nothing judged wrong", 0,
           rdcu_rtc.fast + rdcu_rtc.ahead + rdcu_rtc.behind);
    log_once();
}

/* a pause before one of a reading's accesses, at any point of the second or
   begun 300 us before an update; every pause but one of a whole minute is
   seen where it would make the reading wrong: no reading made of registers in
   their update, and none whose time registers showed two times */
#define NP 5
static u32 pause_seen[2][NP], pause_unseen[2][NP], pause_torn[2][NP], pause_behind[2][NP], pause_ahead[2][NP];

static void case_pause(int pi, double p, int k, int aligned)
{
    static char name[112];
    u32 d0, a0, b0, w0;
    sprintf(name, "a pause of %.4f s before access %d%s", p, k, aligned ? ", begun 300 us before an update" : "");
    setup(name, 65536UL, k & 1, k & 3, 11 * 3600.0 + 45.25, 0.0);
    sim_reads(3, 300.0);
    to_due();
    if (aligned) {
        double e = rtc_e(), dt = (1.0 - 300e-6) - (e - floor(e));
        while (dt < 0.002) dt += 1.0;
        advance(SEC(dt / (1.0 + rtc_drift)) - 24);
    }
    d0 = rdcu_rtc.uip + rdcu_rtc.set + rdcu_rtc.bad;
    a0 = rdcu_rtc.ahead;
    b0 = rdcu_rtc.behind;
    w0 = rdcu_rtc.reads;
    pause_at = (u32)k;
    pause_len = SEC(p);
    strict = 0;
    icall(RDCU_FROM_IDLE);
    pause_at = 0;
    if (rdcu_rtc.uip + rdcu_rtc.set + rdcu_rtc.bad != d0) {
        pause_seen[aligned][pi]++;
    } else if (rdcu_rtc.reads != w0) {
        pause_unseen[aligned][pi]++;
        if (rd_garbage || rd_torn) pause_torn[aligned][pi]++;
        if (p < 59.5 || p > 60.5)
            expect(!rd_garbage && !rd_torn, "a reading the pause made wrong deferred", 0, rd_garbage + 2 * rd_torn);
    }
    strict = 1;
    sim(200.0);
    pause_ahead[aligned][pi] += rdcu_rtc.ahead - a0;
    pause_behind[aligned][pi] += rdcu_rtc.behind - b0;
    expect(rdcu_rtc.fast == 0, "no faster rate detected", 0, rdcu_rtc.fast);
    expect(rdcu_rtc.ahead - a0 <= 1, "at most one window judged ahead", 1, rdcu_rtc.ahead - a0);
    expect(rdcu_rtc.behind - b0 <= 1, "at most one window judged behind", 1, rdcu_rtc.behind - b0);
    log_once();
}

/* a clock answering FFh; one stopped with a valid time; one stopped and started */
static void case_none(void)
{
    setup("a clock answering FFh", 65536UL, 1, 2, 0.0, 0.0);
    rtc_none = 1;
    sim(300.0);
    expect(rdcu_rtc.off == 1 && rdcu_rtc.bad == 8, "off after eight unreadable", 8, rdcu_rtc.bad);
    expect(rdcu_rtc.reads == 0 && log_none == 1, "nothing read, the line logged", 1, log_none);
    log_once();
}

static void case_stopped(int c)
{
    setup(c == CAD_IDLE ? "a clock stopped with a valid time, idle points" : "a clock stopped with a valid time, the timer",
          65536UL, 1, 0, 15 * 3600.0 + 0.5, 0.0);
    cad = c;
    rtc_stop();
    sim(1500.0);
    expect(rdcu_rtc.still == 8 && rdcu_rtc.off == 1, "off after eight not advancing", 8, rdcu_rtc.still);
    expect(rdcu_rtc.fast == 0 && rdcu_rtc.ahead == 0 && rdcu_rtc.behind == 0, "nothing judged", 0,
           rdcu_rtc.fast + rdcu_rtc.ahead + rdcu_rtc.behind);
    expect(log_still == 1, "the line logged", 1, log_still);
    log_once();
}

/* stopped for 20 s and started again: within a window, and across a reading */
static u32 stop_across_fast[2];

static void case_stop20(int c, int across)
{
    static char name[96];
    u64 L;
    sprintf(name, "a clock stopped for 20 s and started again, %s, %s", across ? "across a reading" : "within a window",
            c == CAD_IDLE ? "idle points" : "the timer");
    setup(name, 65536UL, 1, 3, 8 * 3600.0 + 0.5, 0.0);
    cad = c;
    sim_reads(3, 300.0);
    L = t_read - t_read_prev;
    sim(across ? (double)L / HZ - 10.0 : 2.0);
    rtc_stop();
    sim(20.0);
    rtc_go();
    sim(300.0);
    expect(rdcu_rtc.behind == 0, "nothing behind", 0, rdcu_rtc.behind);
    expect(rdcu_rtc.fast == 0, "no faster rate detected", 0, rdcu_rtc.fast);
    if (across) stop_across_fast[c] += rdcu_rtc.ahead;
    log_once();
}

/* the history cleared: ahead, then unreadable or dropped, then ahead */
static void case_history(int dropped)
{
    u32 w0;
    int a, b;
    setup(dropped ? "the history cleared by a dropped reading" : "the history cleared by an unreadable reading",
          65536UL, 1, 2, 12 * 3600.0 + 0.25, 0.0);
    sim_reads(3, 300.0);
    sim(10.0);
    rtc_settime(rtc_e() - 5.0);
    sim_reads(rdcu_rtc.reads + 1, 100.0);
    sim(10.0);
    rtc_settime(rtc_e() - 5.0);
    sim_reads(rdcu_rtc.reads + 1, 100.0);
    expect(rdcu_rtc.ahead == 2, "two windows ahead", 2, rdcu_rtc.ahead);
    if (dropped) {
        rtc_frozen = shown(&a, &b);
        rtc_set = 1;
        for (b = 0; !rdcu_rtc.dropped && b < 600; b++) sim(1.0);
        rtc_set = 0;
        rtc_settime(rtc_e() - 8.0);     /* the next window made ahead again */
    } else {
        to_due();
        rtc_settime(rtc_e() - 8.0);     /* the retry after it a window ahead again */
        rtc_div = 0x70;         /* the divider held in reset for one attempt */
        icall(RDCU_FROM_IDLE);
        rtc_div = 0x20;
        expect(rdcu_rtc.bad == 1, "unreadable once", 1, rdcu_rtc.bad);
    }
    sim(100.0);
    expect(rdcu_rtc.ahead == 3 && rdcu_rtc.fast == 0, "ahead again, no faster rate", 0, rdcu_rtc.fast);
    /* a faster rate now: three more windows ahead in a row before it is logged */
    w0 = rdcu_rtc.windows;
    change(32768UL, 1, 0);
    sim(300.0);
    expect(detected && w_detect - w0 >= 3, "three more windows ahead first", 3, w_detect - w0);
    log_once();
}

/* IRQ0 held off, and a gap inside a call: behind, never ahead; a start after a long gap */
static void case_lost(int kind)
{
    static const char *names[4] = { "IRQ0 held off for 4 s between calls", "a gap of 4 s inside a call",
                                    "a start after a gap of 10 minutes", "a gap of 10 minutes, no start" };
    u32 r0, w0;
    setup(names[kind], 65536UL, 1, 1, 6 * 3600.0 + 0.75, 0.0);
    sim_reads(3, 300.0);
    sim(7.0);
    r0 = rdcu_rtc.restarts;
    w0 = rdcu_rtc.windows;
    if (kind == 0) {
        ints_on = 0;
        advance(SEC(4.0));
        sti();
    } else if (kind == 1) {
        ints_on = 0;
        rdcu_pit_enter();
        advance(SEC(4.0));
        rdcu_pit_leave();
        sti();
    } else {
        advance(SEC(600.0));
        if (kind == 2) {
            ints_on = 0;
            rdcu_pit_enter();
            rdcu_rtc_start();
            rdcu_pit_leave();
            sti();
        }
    }
    sim(200.0);
    expect(rdcu_rtc.ahead == 0 && rdcu_rtc.fast == 0, "never ahead", 0, rdcu_rtc.ahead);
    if (kind < 2) expect(rdcu_rtc.behind >= 1, "behind", 1, rdcu_rtc.behind);
    else expect(rdcu_rtc.behind == 0 && rdcu_rtc.restarts == r0 + 1 && rdcu_rtc.windows > w0,
                "a restart, nothing judged across the gap", r0 + 1, rdcu_rtc.restarts);
    log_once();
}

/* the idle point first, the timer after the grace; a resident program on
   INT 28h ahead of this driver, between its write of 70h and its read of 71h */
static void case_points(void)
{
    u32 r0;
    setup("idle points only after the grace", 65536UL, 1, 2, 9 * 3600.0, 0.0);
    sim_reads(2, 200.0);
    to_due();
    idle_from = t + SEC(12.0);
    r0 = rdcu_rtc.reads;
    sim(15.0);
    expect(rdcu_rtc.reads == r0 + 1 && rdcu_rtc.idle_reads == r0, "the timer made it after the grace", r0,
           rdcu_rtc.idle_reads);
    log_once();

    setup("a resident program on INT 28h ahead, mid-access", 65536UL, 1, 2, 9 * 3600.0, 0.0);
    sim(60.0);
    expect(clobbered == 0, "nothing disturbed before a reading", 0, clobbered);
    r0 = acc_calls;
    tsr28 = 1;
    sim(200.0);
    tsr28 = 0;
    expect(clobbered == acc_calls - r0 && clobbered > 0,
           "register D read by the program, at each call that read the clock and only there", acc_calls - r0, clobbered);
    printf("rtcmodel: %s: the program's %lu reads of 71h, %lu of them register D (the limit's case)\n", cname,
           prog_reads, clobbered);
    log_once();
}

/* the NMI masked by a program through 70h bit 7 before a reading */
static void case_nmi(void)
{
    u32 r0;
    setup("the NMI masked by a program before a reading", 65536UL, 1, 2, 9 * 3600.0, 0.0);
    sim_reads(2, 200.0);
    to_due();
    prog_out70(0x8D);
    r0 = rdcu_rtc.reads;
    icall(RDCU_FROM_IDLE);
    expect(rdcu_rtc.reads == r0 + 1, "the reading made", r0 + 1, rdcu_rtc.reads);
    expect(!(idx & 0x80), "the NMI unmasked after it, as the limit says", 0, idx & 0x80);
    log_once();
}

/* /NORTCCHK (roadmap question 172): the check off at INIT, before the first
   call, as ent_init has it; then an hour at each cadence, a faster rate
   written, a resident program on INT 28h mid-access, the NMI masked by a
   program, the look's patterns, the RTC's interrupt and a start again
   (RDCU_TA_START): no CMOS access, nothing counted, the switch's line once */
static void case_switch(int c)
{
    static const u8 pat[2] = { 0xE4, 0x71 };
    u32 a0, c0, i, z;
    setup(c == CAD_IDLE ? "/NORTCCHK, idle points" : "/NORTCCHK, the timer", 65536UL, 1, 2, 9 * 3600.0, 0.0);
    /* setup's load again, the switch read at INIT before the first call */
    rdcu_rtc_reset();
    rdcu_rtc_start();
    rdcu_rtc_off();
    a0 = acc_all;
    c0 = calls;
    prog_out70(0x8D);           /* the NMI masked, register D selected, by a program */
    icall(RDCU_FROM_TIMER);
    cad = c;
    fine_all = 1;               /* a call at every IRQ0, and every 10 ms from an idle point */
    sim(3600.0);
    change(1193UL, 1, 1);
    rmax = 60.0;
    sim(400.0);
    change(65535UL, 1, 1);
    rmax = 1.1;
    tsr28 = 1;
    cad = CAD_IDLE;
    sim(120.0);
    tsr28 = 0;
    prog_out70(0x8D);
    code_at(0, pat, 2);
    cad = CAD_TIMER;
    sim(120.0);
    code_clear();
    icall(RDCU_FROM_RTC);
    rdcu_rtc_start();
    cad = c;
    sim(600.0);
    expect(acc_all == a0, "no CMOS access with /NORTCCHK", 0, acc_all - a0);
    expect(idx == 0x8D, "the index and the NMI mask as the program left them", 0x8D, idx);
    expect(clobbered == 0 && prog_reads > 0, "the resident program's reads not disturbed", 0, clobbered);
    z = rdcu_rtc.reads + rdcu_rtc.uip + rdcu_rtc.set + rdcu_rtc.bad + rdcu_rtc.still + rdcu_rtc.peeked
        + rdcu_rtc.forced + rdcu_rtc.dropped + rdcu_rtc.restarts + rdcu_rtc.windows + rdcu_rtc.ahead
        + rdcu_rtc.behind + rdcu_rtc.fast + rdcu_rtc.off + rdcu_rtc.clk_max;
    expect(z == 0, "nothing counted with /NORTCCHK", 0, z);
    expect(log_switch == 1, "the switch's line once", 1, log_switch);
    i = log_fast + log_behind + log_none + log_still + log_other;
    expect(i == 0, "no other line of the check's", 0, i);
    printf("rtcmodel: %s: %lu calls, %lu CMOS accesses, the switch's line %lu\n", cname, calls - c0, acc_all - a0, log_switch);
}

/* the look over a table of byte sequences and addresses */
struct look_row {
    const char *what;
    u32 ss, sp, cs, ip;
    s32 off;
    u8 b[3];
    int n;
    int peek;                   /* 1 deferred, 0 read at once */
};
static const struct look_row looks[] = {
    { "no pattern", 0x2000, 0x100, 0x3000, 0x100, 0, { 0x90 }, 1, 0 },
    { "out 70h, al just before IP", 0x2000, 0x100, 0x3000, 0x100, -2, { 0xE6, 0x70 }, 2, 1 },
    { "out 70h, al at IP (about to be made)", 0x2000, 0x100, 0x3000, 0x100, 0, { 0xE6, 0x70 }, 2, 0 },
    { "out 70h, al three bytes before IP", 0x2000, 0x100, 0x3000, 0x100, -3, { 0xE6, 0x70 }, 2, 0 },
    { "in al, 71h at IP", 0x2000, 0x100, 0x3000, 0x100, 0, { 0xE4, 0x71 }, 2, 1 },
    { "in al, 71h at IP + 6", 0x2000, 0x100, 0x3000, 0x100, 6, { 0xE4, 0x71 }, 2, 1 },
    { "in al, 71h at IP + 7 (its second byte outside)", 0x2000, 0x100, 0x3000, 0x100, 7, { 0xE4, 0x71 }, 2, 0 },
    { "in al, 71h before IP", 0x2000, 0x100, 0x3000, 0x100, -2, { 0xE4, 0x71 }, 2, 0 },
    { "out 71h, al at IP + 3", 0x2000, 0x100, 0x3000, 0x100, 3, { 0xE6, 0x71 }, 2, 1 },
    { "mov dx, 71h at IP", 0x2000, 0x100, 0x3000, 0x100, 0, { 0xBA, 0x71, 0x00 }, 3, 1 },
    { "mov dx, 71h at IP + 5", 0x2000, 0x100, 0x3000, 0x100, 5, { 0xBA, 0x71, 0x00 }, 3, 1 },
    { "mov dx, 71h at IP + 6 (outside)", 0x2000, 0x100, 0x3000, 0x100, 6, { 0xBA, 0x71, 0x00 }, 3, 0 },
    { "mov dx, 70h", 0x2000, 0x100, 0x3000, 0x100, 0, { 0xBA, 0x70, 0x00 }, 3, 0 },
    { "CS:IP at linear 0", 0x2000, 0x100, 0x0000, 0x0000, 0, { 0xE4, 0x71 }, 2, 0 },
    { "CS:IP at linear 1", 0x2000, 0x100, 0x0000, 0x0001, 0, { 0xE4, 0x71 }, 2, 0 },
    { "CS:IP at linear 2", 0x2000, 0x100, 0x0000, 0x0002, 0, { 0xE4, 0x71 }, 2, 1 },
    { "IP FFFEh", 0x2000, 0x100, 0x4000, 0xFFFE, 0, { 0xE4, 0x71 }, 2, 1 },
    { "IP FFFFh, the bytes after it in memory", 0x2000, 0x100, 0x4000, 0xFFFF, 0, { 0xE4, 0x71 }, 2, 1 },
    { "the ten bytes ending at FFFFFh", 0x2000, 0x100, 0xF000, 0xFFF8, 6, { 0xE4, 0x71 }, 2, 1 },
    { "a byte at 100000h (the HMA, or wrapped low memory)", 0x2000, 0x100, 0xF000, 0xFFF9, 0, { 0xE4, 0x71 }, 2, 0 },
    { "CS:IP in the HMA", 0x2000, 0x100, 0xFFFF, 0x0100, 0, { 0xE4, 0x71 }, 2, 0 },
    { "the frame ending at FFFFFh", 0xF000, 0xFFFA, 0x3000, 0x100, 0, { 0xE4, 0x71 }, 2, 1 },
    { "the frame in the HMA", 0xFFFF, 0x0100, 0x3000, 0x100, 0, { 0xE4, 0x71 }, 2, 0 },
    { "the frame wrapped within SS, SP FFFEh (IP at SS:0, CS at SS:2)", 0x2000, 0xFFFE, 0x3000, 0x100, 0, { 0xE4, 0x71 }, 2, 1 },
    { "the frame wrapped within SS, SP FFFCh (IP at SS:FFFEh, CS at SS:0)", 0x2000, 0xFFFC, 0x3000, 0x100, 0, { 0xE4, 0x71 }, 2, 1 },
    { "the frame wrapped within SS at FFFFh, its words in the first megabyte", 0xF000, 0xFFFE, 0x3000, 0x100, 0, { 0xE4, 0x71 }, 2, 1 },
};

/* the timer calls until one attempts a reading: deferred by the look, or made */
static void until_attempt(void)
{
    u32 p0 = rdcu_rtc.peeked, r0 = rdcu_rtc.reads, u0 = rdcu_rtc.uip;
    double s = 0;
    while (rdcu_rtc.peeked == p0 && rdcu_rtc.reads == r0 && rdcu_rtc.uip == u0 && s < 60.0) {
        sim(0.02);
        s += 0.02;
    }
}

static void case_look(void)
{
    u32 i, p0, r0;
    setup("the look at the interrupted code", 65536UL, 1, 2, 9 * 3600.0, 0.0);
    cad = CAD_TIMER;
    sim_reads(2, 200.0);
    for (i = 0; i < sizeof(looks) / sizeof(looks[0]); i++) {
        const struct look_row *l = &looks[i];
        to_due();
        frame(l->ss, l->sp, l->cs, l->ip);
        code_clear();
        code_at(l->off, l->b, l->n);
        p0 = rdcu_rtc.peeked;
        r0 = rdcu_rtc.reads;
        until_attempt();
        checks++;
        if (l->peek ? rdcu_rtc.peeked != p0 + 1 || rdcu_rtc.reads != r0 : rdcu_rtc.peeked != p0 || rdcu_rtc.reads != r0 + 1)
            printf("FAIL the look: %s: deferred %lu, read %lu\n", l->what, rdcu_rtc.peeked - p0, rdcu_rtc.reads - r0),
                failures++;
        /* the next reading made with nothing to find */
        code_clear();
        frame(0x2000, 0x100, 0x3000, 0x100);
        code_clear();
        if (rdcu_rtc.reads == r0) {
            until_attempt();
            expect(rdcu_rtc.reads == r0 + 1, "made at the next call", r0 + 1, rdcu_rtc.reads);
        }
    }
    /* a pattern in an operand (mov ax, 71E4h): three deferrals, the fourth read */
    to_due();
    {
        static const u8 op[3] = { 0xB8, 0xE4, 0x71 };
        code_at(1, op, 3);
    }
    p0 = rdcu_rtc.peeked;
    r0 = rdcu_rtc.reads;
    for (i = 0; i < 4; i++) until_attempt();
    expect(rdcu_rtc.peeked == p0 + 3 && rdcu_rtc.forced == 1 && rdcu_rtc.reads == r0 + 1,
           "three deferrals, the fourth read", 3, rdcu_rtc.peeked - p0);
    code_clear();
    /* an idle point never looks */
    to_due();
    code_at(0, looks[4].b, 2);
    p0 = rdcu_rtc.peeked;
    r0 = rdcu_rtc.reads;
    icall(RDCU_FROM_IDLE);
    expect(rdcu_rtc.peeked == p0 && rdcu_rtc.reads == r0 + 1, "an idle point reads with no look", r0 + 1,
           rdcu_rtc.reads);
    code_clear();
    /* the RTC's interrupt never reads */
    to_due();
    r0 = rdcu_rtc.reads;
    icall(RDCU_FROM_RTC);
    expect(rdcu_rtc.reads == r0, "nothing from the RTC's interrupt", r0, rdcu_rtc.reads);
    log_once();
}

/* a hook ahead of this driver on INT 08h passing on one IRQ0 in 55 at 1,193 */
static void case_chain(int c)
{
    setup(c == CAD_IDLE ? "1193 with a hook passing on one IRQ0 in 55, idle points"
                        : "1193 with a hook passing on one IRQ0 in 55, the timer", 65536UL, 1, 2, 9 * 3600.0, 0.0);
    cad = c;
    sim_reads(3, 300.0);
    pass_every = 55;
    change(1193UL, 1, 1);
    rmax = 3.0;
    sim(400.0);
    printf("rtcmodel: %s: readings %lu, windows %lu, ahead %lu, behind %lu, a faster rate %lu\n", cname,
           rdcu_rtc.reads, rdcu_rtc.windows, rdcu_rtc.ahead, rdcu_rtc.behind, rdcu_rtc.fast);
    log_once();
}

/* RTCMODEL_ONLY, where set, names the groups to run (for working on the model) */
static int group(const char *g)
{
    const char *o = getenv("RTCMODEL_ONLY");
    return !o || strstr(o, g) != NULL;
}

int main(void)
{
    int i, c, f, k;
    static const double pauses[NP] = { 0.001, 0.0025, 1.1, 59.0, 60.0 };
    for (i = 0; i < 31; i++) sweep_r[i] = 1.0 + i * 0.01;
    sweep_r[31] = 1.5;
    sweep_r[32] = 2.0;
    sweep_r[33] = 4.0;
    sweep_r[34] = 16.0;
    sweep_r[35] = 55.0;
    memset(mem, 0x90, sizeof(mem));
    trace_reads = getenv("RTCMODEL_READS") != NULL;

    /* an hour with no change: the BIOS divisor and section 4.20's, drift at both ends, each cadence and format */
    if (group("quiet")) for (c = 0; c < 2; c++)
        for (f = 0; f < 4; f++) {
            case_quiet("the BIOS divisor", 65536UL, 1, c, f & 1 ? 200e-6 : -200e-6, f, 3600.0, 0);
        }
    if (group("quiet")) case_quiet("the BIOS divisor, mode 2", 65536UL, 0, CAD_TIMER, 0.0, 2, 3600.0, 1);
    if (group("quiet")) case_quiet("the BIOS divisor", 65536UL, 1, CAD_IDLE, 200e-6, 3, 3600.0, 1);
    if (group("quiet")) case_quiet("divisor 11932, mode 3", 11932UL, 1, CAD_IDLE, 200e-6, 2, 3600.0, 0);
    if (group("quiet")) case_quiet("divisor 11932, mode 2", 11932UL, 0, CAD_TIMER, -200e-6, 0, 3600.0, 0);
    if (group("quiet")) case_quiet("divisor 11931, mode 2", 11931UL, 0, CAD_IDLE, -200e-6, 1, 3600.0, 0);
    if (group("quiet")) case_quiet("divisor 32767, mode 3", 32767UL, 1, CAD_TIMER, 200e-6, 3, 3600.0, 0);
    if (group("quiet")) case_quiet("divisor 65533, mode 3, taken as 65536", 65533UL, 1, CAD_TIMER, -200e-6, 2, 3600.0, 0);
    if (group("quiet")) case_quiet("divisor 65400, mode 2, taken as 65536", 65400UL, 0, CAD_IDLE, 200e-6, 0, 3600.0, 0);

    /* 65,536 written 32,768 and 1,193, by a count alone and by a control word, each mode and cadence */
    if (group("change")) for (c = 0; c < 2; c++)
        for (k = 0; k < 4; k++) {
            static char name[120];
            sprintf(name, "65536 written %s by %s, mode %d, %s", k & 2 ? "1193" : "32768",
                    k & 1 ? "a control word" : "a count alone", (k + c) & 1 ? 3 : 2,
                    c == CAD_IDLE ? "idle points" : "the timer");
            case_change(name, (k + c) & 1, k & 2 ? 1193UL : 32768UL, k & 1, c);
        }

    if (group("set")) case_set("the clock set back 5 s", -5.0, 0.3, 2);
    if (group("set")) case_set("the clock set back 29 s", -29.0, 0.3, 0);
    if (group("set")) case_set("the clock set back 29 s late in a window", -29.0, 0.95, 1);
    if (group("set")) case_set("the clock set back an hour", -3600.0, 0.5, 3);
    if (group("set")) case_set("the clock set forward a minute", 60.0, 0.5, 2);
    if (group("set")) case_set("the clock set forward an hour", 3600.0, 0.5, 0);

    if (group("midnight")) for (f = 0; f < 4; f++) {
        static char name[4][2][96];
        sprintf(name[f][0], "midnight crossed, %s", fmt_name[f]);
        sprintf(name[f][1], "noon crossed, %s", fmt_name[f]);
        case_midnight(name[f][0], 86400.0 - 130.6, f, f & 1);
        case_midnight(name[f][1], 43200.0 - 130.6, f, (f & 1) ^ 1);
    }

    if (group("update")) for (f = 0; f < 4; f++) case_update(f);
    if (group("held")) case_set_held();
    if (group("pause")) for (i = 0; i < NP; i++)
        for (k = 1; k <= 15; k++) {
            case_pause(i, pauses[i], k, 0);
            case_pause(i, pauses[i], k, 1);
        }
    if (group("stopped")) {
        case_none();
        case_stopped(CAD_IDLE);
        case_stopped(CAD_TIMER);
    }
    if (group("stopped")) for (c = 0; c < 2; c++) {
        case_stop20(c, 0);
        case_stop20(c, 1);
    }
    if (group("history")) {
        case_history(0);
        case_history(1);
    }
    if (group("lost")) for (k = 0; k < 4; k++) case_lost(k);
    if (group("points")) {
        case_points();
        case_nmi();
    }
    if (group("look")) case_look();
    if (group("switch")) {
        case_switch(CAD_IDLE);
        case_switch(CAD_TIMER);
    }
    if (group("chain")) {
        case_chain(CAD_IDLE);
        case_chain(CAD_TIMER);
    }
    if (group("sweep")) {
        sweep(CAD_IDLE);
        sweep(CAD_TIMER);
    }
    report_case();

    for (c = 0; c < 2; c++)
        for (i = 0; i < NP; i++)
            printf("rtcmodel: pauses of %.4f s before each of 15 accesses%s: seen and deferred %lu, unseen %lu (of "
                   "them made wrong %lu), windows then ahead %lu, behind %lu\n", pauses[i],
                   c ? ", begun 300 us before an update" : "", pause_seen[c][i], pause_unseen[c][i], pause_torn[c][i],
                   pause_ahead[c][i], pause_behind[c][i]);
    printf("rtcmodel: stopped 20 s across a reading: windows ahead %lu (idle points), %lu (the timer), no faster "
           "rate\n", stop_across_fast[CAD_IDLE], stop_across_fast[CAD_TIMER]);
    printf("rtcmodel: the sweep, of 80 runs each (ten phases, eight places of the change):\n");
    printf("rtcmodel:     r    idle points: detected, most windows, longest s    the timer: detected, most windows, longest s\n");
    for (i = 0; i < NR; i++)
        printf("rtcmodel:  %5.2f   %2lu  %lu  %6.1f      %2lu  %lu  %6.1f\n", sweep_r[i], sw_det[CAD_IDLE][i],
               sw_wmax[CAD_IDLE][i], sw_lat[CAD_IDLE][i], sw_det[CAD_TIMER][i], sw_wmax[CAD_TIMER][i],
               sw_lat[CAD_TIMER][i]);
    printf("rtcmodel: %lu checks, %lu failures; %lu calls\n", checks, failures, calls);
    return failures ? 1 : 0;
}
