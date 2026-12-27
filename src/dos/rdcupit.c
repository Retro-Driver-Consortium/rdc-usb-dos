/* rdcupit.c - RDCUCORE.BIN, the third milestone: the PIT clock, on a processor
   with no time stamp counter.

   Written new in rdc-usb-dos (design record 0002, sections 1 and 4.4); not from
   WINUSB, whose DOS host times by the counter alone. T, the time since the
   epoch in PIT input clocks (1,193,182 a second), is Q x D + pos: D the divisor
   measured at init, Q the rising edges of channel 0's output since the epoch,
   pos the place in the current period (record 0002, section 1, "The edge
   count", and section 4.4).

   Q is counted here. Inside a call, by the phase: one edge each time pos goes
   down. At a call's first reading, by the edges shown since the last reading:
   the shell's own count of IRQ0s (N) and the edges pending in the PIC (p),
   and at least one if pos went down. An edge counted before it is shown (the
   phase saw it, and N and p do not show it yet) is owed, and is not counted
   again when it is shown. At a call's last reading, the owed edges the PIC can
   no longer show are lost (section 1's L): all of them when the PIC holds an
   edge, all but one when it does not. On a PC the PIC shows an edge as the
   count reloads, so nothing stays owed past a call's end and Q = N + p + L as
   section 1 has it; an emulator may raise IRQ0 later than its count reloads,
   and the owed edge then keeps Q from counting that edge twice or going back.

   Every function here runs inside a call into the image, interrupts off. The
   arithmetic is done in 32-bit halves (no C library, roadmap question 15).
   Built also for the build host with RDCU_PIT_MODEL defined, against a model of
   the PIT and the PIC (tests/dos-host/pitmodel.c), which supplies the ports and
   the log. */
#ifdef RDCU_PIT_MODEL
#include "pitmodel.h"
#else
#include "rdcucpu.h"
#include "rdcutest.h"
#define pit_inb(p)      inb(p)
#define pit_outb(p, v)  outb(p, v)
#endif
#include "rdcupit.h"

#define PIT_HZ          1193182UL
#define MEASURE_MAX     4000000UL   /* readings at most while the divisor is measured */
#define STILL_MAX       100000UL    /* readings of one count: channel 0 stopped */
#define ABOVE_SLACK     16          /* counts above D taken as D without a detection */

struct rdcu_pit_stats rdcu_pit;

static volatile u32 *irq0;      /* the shell's count of IRQ0s, N */
static u32 D, half, m3;         /* the divisor; D / 2; mode 3 (else mode 2) */
static u32 st_mode;             /* the status byte's mode bits as measured */
static u32 N0;                  /* N at the epoch */
static u32 S;                   /* the edges shown (N - N0 + p) as last accounted */
static u32 owed;                /* edges counted, not yet shown */
static u32 Q, pos_last;
static u32 Thi, Tlo;            /* the latest T given out: it never goes back */
static u32 inside;              /* a call's first reading made, its last not yet */
static u32 out_last;            /* OUT at the last reading */
static u32 rd_full, rd_join;    /* the reading under way: one with the PIC's bits; a call's first */
static u32 rd_r1, rd_r2;        /* its request bit before and after the count */
static u32 zero_amb;            /* a call's first reading read a 0 its history does not place */
static u32 ok;

/* ---- arithmetic in 32-bit halves ---- */

static void mul32(u32 a, u32 b, u32 *hi, u32 *lo)
{
    u32 al = a & 0xFFFF, ah = a >> 16, bl = b & 0xFFFF, bh = b >> 16;
    u32 ll = al * bl, lh = al * bh, hl = ah * bl, hh = ah * bh;
    u32 mid = (ll >> 16) + (lh & 0xFFFF) + (hl & 0xFFFF);
    *lo = (ll & 0xFFFF) | (mid << 16);
    *hi = hh + (lh >> 16) + (hl >> 16) + (mid >> 16);
}

/* hi:lo / d with hi < d: the quotient, and the remainder through rem */
static u32 divrem(u32 hi, u32 lo, u32 d, u32 *rem)
{
    u32 q = 0, r = hi;
    int i;
    for (i = 31; i >= 0; i--) {
        u32 top = r >> 31;
        r = (r << 1) | ((lo >> i) & 1);
        q <<= 1;
        if (top || r >= d) {
            r -= d;
            q |= 1;
        }
    }
    *rem = r;
    return q;
}

/* ---- the readings ---- */

static u32 pic_irr(void)
{
    pit_outb(0x20, 0x0A);               /* OCW3: read the request register */
    return pit_inb(0x20) & 1;
}

static u32 pic_isr(void)
{
    u32 v;
    pit_outb(0x20, 0x0B);               /* OCW3: read the in-service register */
    v = pit_inb(0x20) & 1;
    pit_outb(0x20, 0x0A);               /* the request register again, as the BIOS leaves it */
    return v;
}

/* channel 0 by the read-back command: the status byte and the count, as read
   (0 to 65,535; what a 0 means is position's and rdcu_pit_init's) */
static u32 readback(u32 *st)
{
    u32 lo, hi;
    pit_outb(0x43, 0xC2);
    *st = pit_inb(0x40);
    lo = pit_inb(0x40);
    hi = pit_inb(0x40);
    return lo | (hi << 8);
}

/* A count read as 0. In mode 2 it is 65,536, the count reloaded (the 8254
   counts N down to 1). In mode 3 it is either the reload of 65,536, the first
   clock of a half, or, with an odd divisor, the 8254's extra clock at 0 that
   ends the high half (its data sheet, Mode 3 and Figure 18), D / 2 into the
   period; the divisor taken does not tell them apart (one near 65,536 is
   taken as 65,536, and channel 0 may have been written since). With OUT low
   it is the low half's first clock either way: D / 2. With OUT high it is
   told by what was read before it:
   - the request bit set during this reading (an edge at the count): the reload;
   - inside a call (no PIC bits read), or at its last reading: by the OUT of
     the reading before, which differs from this one's at a reload and is
     the same at the high half's end while the two are less than half a period
     apart; read wrong across a longer gap, the reading is placed half a
     period behind, never ahead, and no edge is counted twice;
   - at a call's first reading, which may come any time after the reading
     before: the high half's end where OUT was high before and the PIC shows
     no edge (on a PC a reload raises IRQ0 at the count, with interrupts off,
     and an IRQ0 taken before the call cannot have been followed by the call's
     reading within that one clock); where OUT was low before, the period's
     start, the place going down counting the edge that OUT's rise shows
     (owed where N and p do not show it, as with interrupts kept off and the
     request bit already counted); and where OUT was high before with the
     request bit set, neither: join takes the period's start where N and p
     show an edge since the last reading, and where they show none, the last
     place, counting no edge by the place going down. T then behind, never
     ahead, and an edge counted once. */
static u32 zero_place(u32 st)
{
    if (!m3) {
        if (0x10000UL > D + ABOVE_SLACK && !rdcu_pit.above_d++)
            rdcu_log("dos: pit: a count above the divisor: the clock goes on as measured\n");
        return 0;
    }
    if (!(st & 0x80)) return half;
    if (rd_full && !rd_r1 && rd_r2) return 0;
    if (!rd_join) return out_last ? half : 0;
    if (out_last && !rd_r1 && !rd_r2) return half;
    rdcu_pit.zero_skip++;
    /* OUT low at the reading before and high now: OUT rose between, an edge
       whichever 0 this is; the period's start, the place going down, counts
       it (owed, where N and p do not show it) */
    if (!out_last) return 0;
    zero_amb = 1;
    return 0;
}

/* the place in the period, in input clocks, from one read-back */
static u32 position(u32 c, u32 st)
{
    rdcu_pit.readings++;
    if (((st >> 1) & 3) != st_mode) {
        if (!rdcu_pit.mode_seen++) rdcu_log("dos: pit: channel 0's mode changed: the clock goes on as measured\n");
    }
    if (!c) {
        u32 pos = zero_place(st);
        out_last = (st & 0x80) != 0;
        return pos;
    }
    out_last = (st & 0x80) != 0;
    if (c > D) {
        /* a few counts above D are the measurement's own error (rdcu_pit_init) */
        if (c > D + ABOVE_SLACK && !rdcu_pit.above_d++)
            rdcu_log("dos: pit: a count above the divisor: the clock goes on as measured\n");
        c = D;
    }
    if (!m3) return D - c;
    return (D - c) / 2 + ((st & 0x80) ? 0 : half);
}

/* a reading with the PIC's bits: pos; the edges pending at it, p; whether the
   PIC holds an edge now, irr */
static u32 read_full(u32 *p, u32 *irr)
{
    u32 r1, s, r2, st, c, pos;
    r1 = pic_irr();
    s = pic_isr();
    c = readback(&st);
    r2 = pic_irr();
    rd_full = 1;
    rd_r1 = r1;
    rd_r2 = r2;
    pos = position(c, st);
    rd_full = 0;
    *p = r1 + s;
    *irr = r2;
    if (!r1 && r2) {
        /* the edge came during the reading: is the count after it? */
        if (m3 ? (st & 0x80) != 0 : pos < half) (*p)++;
        rdcu_pit.boundary++;
    }
    return pos;
}

/* the edges shown since they were last accounted, less those already counted
   (owed): the shown edges not yet in Q */
static u32 shown_new(u32 p)
{
    u32 m = (*irq0 - N0) + p, k = m - S;
    if ((s32)k < 0) {
        rdcu_pit.shown_back++;
        return 0;
    }
    S = m;
    if (k >= owed) {
        k -= owed;
        owed = 0;
        return k;
    }
    owed -= k;
    return 0;
}

/* T from Q and pos, held from going back; its low half returned */
static u32 make_t(u32 pos)
{
    u32 hi, lo, l2;
    mul32(Q, D, &hi, &lo);
    l2 = lo + pos;
    if (l2 < lo) hi++;
    lo = l2;
    if (hi < Thi || (hi == Thi && lo < Tlo)) {
        rdcu_pit.held++;
        return Tlo;
    }
    Thi = hi;
    Tlo = lo;
    return lo;
}

/* the first reading of a call: the edges shown since the last reading, at
   least one if pos went down (that one owed until it is shown) */
static u32 join(void)
{
    u32 p, irr, pos, k, e;
    rd_join = 1;
    pos = read_full(&p, &irr);
    rd_join = 0;
    k = shown_new(p);
    e = pos < pos_last;
    if (zero_amb) {
        /* a 0 not placed: it shows an edge only where N and p do */
        zero_amb = 0;
        e = 0;
        if (!k) pos = pos_last;
    }
    if (k < e) {
        owed += e - k;
        rdcu_pit.early_edges += e - k;
        k = e;
    }
    Q += k;
    if (owed > rdcu_pit.owed_max) rdcu_pit.owed_max = owed;
    pos_last = pos;
    inside = 1;
    rdcu_pit.joins++;
    return make_t(pos);
}

/* ---- the interface ---- */

/* At the init entry, interrupts off: the mode from the status byte, the
   divisor measured across a period, the epoch. 0, or why the clock is not
   used (the reason is logged). */
u32 rdcu_pit_init(volatile u32 *n)
{
    u32 st, st0, c, prev, maxc = 0, reloads = 0, still = 0, i, p, irr, pos;
    irq0 = n;
    ok = 0;
    c = readback(&st0);
    for (i = 0; i < 16; i++) {
        c = readback(&st);
        if ((st & 0x3F) != (st0 & 0x3F)) {
            rdcu_log("dos: pit: channel 0's status not steady: no read-back command (an 8253?)\n");
            return 1;
        }
    }
    if (((st0 >> 4) & 3) != 3) {
        rdcu_log("dos: pit: channel 0 not in low-then-high access mode: no read-back command, or not the BIOS's set-up\n");
        return 1;
    }
    st_mode = (st0 >> 1) & 3;
    if (st_mode != 2 && st_mode != 3) {
        rdcu_log("dos: pit: channel 0 is in mode ");
        rdcu_logu((st0 >> 1) & 7);
        rdcu_log(", neither 2 nor 3\n");
        return 2;
    }
    m3 = st_mode == 3;
    /* the divisor: the largest count read after the first reload seen, over
       whole segments between reloads until they hold about 65,536 clocks of
       counting (one segment at the BIOS divisor; more at a smaller one, so
       that the largest count comes close to D). A count read as 0 is 65,536
       for the reloads, and is left out of the largest count: in mode 3 with an
       odd divisor the 8254 reads 0 for one clock at the end of the high half
       (rdcu_pit_init would otherwise take 65,536), and at the BIOS divisor
       the counts just below 65,536 bring D within the rounding below */
    prev = readback(&st);
    if (!prev) prev = 0x10000UL;
    for (i = 0; i < MEASURE_MAX; i++) {
        u32 raw = readback(&st);
        c = raw ? raw : 0x10000UL;
        if (c > prev) {
            reloads++;
            if (reloads >= 2 && (reloads - 1) * (m3 ? maxc / 2 : maxc) >= 0x10000UL) break;
        }
        if (c == prev) {
            if (++still >= STILL_MAX) break;
        } else {
            still = 0;
        }
        if (reloads >= 1 && raw > maxc) maxc = raw;
        prev = c;
    }
    if (reloads < 2 || maxc < 2) {
        rdcu_log("dos: pit: channel 0's count did not reload: no clock\n");
        return 3;
    }
    rdcu_pit.measured = maxc;
    if (maxc >= 0x10000UL - 256) maxc = 0x10000UL;
    else if (m3 && (maxc & 1)) maxc--;  /* an odd divisor in mode 3: the even value below it */
    D = maxc;
    half = D / 2;
    rdcu_pit.divisor = D;
    rdcu_pit.mode = st_mode;
    out_last = (st & 0x80) != 0;      /* the last count read while measuring, a few clocks before */
    /* the epoch: the edge before this reading */
    Q = 0;
    owed = 0;
    Thi = Tlo = 0;
    pos = read_full(&p, &irr);
    N0 = *irq0;
    S = p;
    pos_last = pos;
    inside = 1;
    make_t(pos);
    ok = 1;
    rdcu_log("dos: pit: mode ");
    rdcu_logu(st_mode);
    rdcu_log(", divisor ");
    rdcu_logu(D);
    rdcu_log(" (largest count read ");
    rdcu_logu(rdcu_pit.measured);
    rdcu_log("): the PIT clock\n");
    return 0;
}

/* a call into the image begins: its first reading joins */
void rdcu_pit_enter(void)
{
    if (ok) join();
}

/* T's low half in input clocks: a reading by the phase inside a call */
u32 rdcu_pit_clk(void)
{
    u32 st, c, pos;
    if (!ok) return 0;
    if (!inside) return join();
    c = readback(&st);
    pos = position(c, st);
    if (pos < pos_last) {
        Q++;
        owed++;
        rdcu_pit.phase_edges++;
    }
    pos_last = pos;
    return make_t(pos);
}

/* a call into the image ends: its last reading; the owed edges the PIC can no
   longer show are lost (section 1's L) */
void rdcu_pit_leave(void)
{
    u32 p, irr, pos, k, lost = 0;
    if (!ok || !inside) return;
    pos = read_full(&p, &irr);
    if (pos < pos_last) {
        Q++;
        owed++;
        rdcu_pit.phase_edges++;
    }
    pos_last = pos;
    k = shown_new(p);
    if (k) {
        /* shown, and not seen by the phase: two readings more than a period apart */
        Q += k;
        rdcu_pit.unphased += k;
    }
    make_t(pos);
    if (owed > rdcu_pit.owed_max) rdcu_pit.owed_max = owed;
    if (irr) {
        lost = owed;
        owed = 0;
    } else if (owed > 1) {
        lost = owed - 1;
        owed = 1;
    }
    if (lost) {
        rdcu_pit.lost += lost;
        if (lost > rdcu_pit.l_max) rdcu_pit.l_max = lost;
    }
    inside = 0;
}

/* T in milliseconds */
u32 rdcu_pit_ms(void)
{
    u32 r, s;
    rdcu_pit_clk();
    s = divrem(Thi, Tlo, PIT_HZ, &r);
    return s * 1000UL + (r * 1000UL) / PIT_HZ;
}

/* at least us microseconds: the input clocks rounded up, and one more for the
   reading's own granularity */
void rdcu_pit_stall(u32 us)
{
    u32 hi, lo, r, want, t0;
    if (!ok) return;
    mul32(us, PIT_HZ, &hi, &lo);
    want = divrem(hi, lo, 1000000UL, &r);
    if (r) want++;
    want++;
    t0 = rdcu_pit_clk();
    while (rdcu_pit_clk() - t0 < want) ;
}

u32 rdcu_pit_ok(void)
{
    return ok;
}

u32 rdcu_pit_edges(void)
{
    return Q;
}
