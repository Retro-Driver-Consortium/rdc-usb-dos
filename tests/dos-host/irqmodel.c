/* irqmodel.c - src/dos/rdcuirq.c against a model of PCI configuration
   mechanism #1, the two PICs' masks, the edge/level registers and the
   real-mode vectors (design record 0004, sections 5.2 and 8, stage 1).

   Written new in rdc-usb-dos; test code, not a driver of this project. Built
   for the build host with Open Watcom 2 and run by scripts\build.ps1 -Target
   src; a failure stops the build.

   The model: up to 16 functions on bus 0, each 256 bytes of configuration
   space. A function keeps command bit 10 or not; its status register's bits
   11 to 15 clear when 1 is written, and any write that reaches offsets 6 or 7
   is counted; an access of CFCh with the address register's enable bit clear,
   or to a function that is not there, reads all ones. The address register
   is checked after every scan against what it held before. */
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include "irqmodel.h"
#include "rdcuirq.h"

#define NFN 16
struct fn {
    u32 present, dev, fn, keeps;
    u8 cfg[256];
};
static struct fn fns[NFN];
static u32 pending_on_open, gone_on_open, read_after_open, command_seq, seq_open, seq;
static u32 pending_after_sample, opened_second, gone_on_close, stuck_closed;
static u32 nfn, cf8, elcr, imr, vec[256], status_writes, wide_writes, checks, failures;

static struct fn *sel(void)
{
    u32 i;
    if (!(cf8 & 0x80000000UL) || ((cf8 >> 16) & 0xFF) != 0) return NULL;
    for (i = 0; i < nfn; i++)
        if (fns[i].present && fns[i].dev == ((cf8 >> 11) & 31) && fns[i].fn == ((cf8 >> 8) & 7)) return &fns[i];
    return NULL;
}

static void cfg_put(struct fn *f, u32 off, u32 v)
{
    if (off == 6 || off == 7) {
        status_writes++;
        if (off == 7) f->cfg[off] &= (u8)~(v & 0xF9);   /* write one to clear */
        return;
    }
    if (off == 5) v = (v & ~0x04UL) | (f->keeps ? (v & 0x04) : 0);     /* command bit 10 */
    f->cfg[off] = (u8)v;
}

static u32 m_in8(u32 port)
{
    if (port == 0x4D0) return elcr & 0xFF;
    if (port == 0x4D1) return elcr >> 8;
    if (port == 0x21) return imr & 0xFF;
    if (port == 0xA1) return imr >> 8;
    return 0xFF;
}

static u32 m_in32(u32 port)
{
    struct fn *f;
    u32 off, v;
    if (port == 0xCF8) return cf8;
    if (port != 0xCFC) return 0xFFFFFFFFUL;
    f = sel();
    if (f == NULL) return 0xFFFFFFFFUL;
    off = cf8 & 0xFC;
    if (f == &fns[1] && off == 4 && seq_open) read_after_open++;
    v = f->cfg[off] | ((u32)f->cfg[off + 1] << 8) | ((u32)f->cfg[off + 2] << 16) | ((u32)f->cfg[off + 3] << 24);
    if (pending_after_sample && opened_second && f == &fns[2] && off == 4) fns[1].cfg[6] |= 8;
    return v;
}

static void m_out8(u32 port, u32 v)
{
    (void)port;
    (void)v;
    wide_writes++;                      /* the scan writes no byte anywhere */
}

static void m_out16(u32 port, u32 v)
{
    struct fn *f = sel();
    u32 off;
    if ((port != 0xCFC && port != 0xCFE) || f == NULL) {
        wide_writes++;
        return;
    }
    off = (cf8 & 0xFC) + (port - 0xCFC);
    if (off == 4) {
        command_seq++;
        if (v & 0x0400) {
            if (gone_on_close == (u32)(f - fns)) f->present = 0;
        } else if (f->cfg[5] & 4) {
            if (stuck_closed == (u32)(f - fns)) return;
            if (f == &fns[1]) {
                seq_open = ++seq;
                if (pending_on_open) f->cfg[6] |= 8;
            }
            if (gone_on_open == (u32)(f - fns)) f->present = 0;
            if (f == &fns[2]) opened_second = 1;
        }
    }
    cfg_put(f, off, v & 0xFF);
    cfg_put(f, off + 1, (v >> 8) & 0xFF);
}

static void m_out32(u32 port, u32 v)
{
    if (port == 0xCF8) cf8 = v;
    else wide_writes++;                 /* the scan writes 32 bits to the address register only */
}

static u32 m_vector(u32 n)
{
    return vec[n & 0xFF];
}

static const struct rdcu_irq_ops ops = { m_in8, m_in32, m_out8, m_out16, m_out32, m_vector };

static void check(int ok, const char *what)
{
    checks++;
    if (!ok) {
        failures++;
        printf("  irqmodel: FAILED: %s\n", what);
    }
}

/* a function: class word (class, subclass, programming interface), pin, line */
static struct fn *add(u32 dev, u32 fn, u32 cls, u32 pin, u32 line, u32 keeps)
{
    struct fn *f = &fns[nfn++];
    memset(f, 0, sizeof *f);
    f->present = 1;
    f->dev = dev;
    f->fn = fn;
    f->keeps = keeps;
    f->cfg[0] = 0x86;
    f->cfg[1] = 0x80;
    f->cfg[2] = (u8)dev;
    f->cfg[4] = 0x07;
    f->cfg[5] = 0x01;
    f->cfg[7] = 0xF8;                   /* every write-one-to-clear bit set: a stray write shows */
    f->cfg[9] = (u8)cls;
    f->cfg[10] = (u8)(cls >> 8);
    f->cfg[11] = (u8)(cls >> 16);
    f->cfg[0x3C] = (u8)line;
    f->cfg[0x3D] = (u8)pin;
    return f;
}

static void world(void)
{
    u32 i;
    nfn = 0;
    memset(fns, 0, sizeof fns);
    cf8 = 0x80001234UL;                 /* as an interrupted program left it */
    elcr = 0x0C00;                      /* lines 10 and 11 level */
    imr = 0x8EB8;                       /* lines 3, 4, 5, 7, 9, 10, 11, 15 masked */
    for (i = 0; i < 256; i++) vec[i] = 0xF000FF53UL;
    status_writes = 0;
    wide_writes = 0;
    add(0, 0, 0x060000, 0, 0, 0);       /* the host bridge, no pin */
}

static struct rdcu_irq_table t;

static void scan(u32 poll, u32 leave)
{
    u32 before = cf8, i, same = 1;
    u8 cmd[NFN][2];
    for (i = 0; i < nfn; i++) {
        cmd[i][0] = fns[i].cfg[4];
        cmd[i][1] = fns[i].cfg[5];
    }
    rdcu_irq_scan(&ops, &t, 0, poll, leave);
    for (i = 0; i < nfn; i++)
        if (cmd[i][0] != fns[i].cfg[4] || cmd[i][1] != fns[i].cfg[5] || fns[i].cfg[7] != 0xF8) same = 0;
    check(cf8 == before, "the configuration address register as it was before the scan");
    check(same, "every command and status register as it was before the scan");
    check(status_writes == 0, "no write reached a status register");
    check(wide_writes == 0, "no write but 16 bits to a command register and 32 to the address register");
}

static void one(const char *what, u32 want)
{
    char line[256];
    scan(0, 0);
    sprintf(line, "%s: one controller, reason %lu (%s), got %lu (%s)", what, want, rdcu_irq_why(want),
            (u32)t.hc[0].why, rdcu_irq_why(t.hc[0].why));
    check(t.nhc == 1 && t.hc[0].why == want, line);
    check(t.all == (u32)(want == RDCU_IRQ_USED), "the one mode for all follows the one controller");
}

/* ---- Stage 4 (record 0004, sections 5.3 to 5.10 and 14) ----

   A model of the two PICs' masks and ends of interrupt, the BIOS tick, and
   rdc-usb-core's entries for up to four controllers: each on a line, running
   or not, admitted or not; switched on (live) by UsbControllerInterrupts
   unless it refuses, off by UsbControllerPolled; a cause pending, which its
   interrupt entry claims and acknowledges only while it is live (a controller
   not switched on raises nothing and its handler claims nothing, rdc-usb-core
   record 0052, section 3); the watchdog's answer scripted. Every PIC write
   and every entry is logged in order, so that the orders the record states
   can be checked. */
#define MC 4
static struct {
    u32 n;
    u32 bdf[MC], line[MC], running[MC], live[MC], pending[MC], refuse[MC], watch[MC];
    u32 mask_owed[MC], off_failures[MC];
    u32 isr_calls[MC], on_calls[MC], off_calls[MC], watch_calls[MC], watch_claims[MC];
} k;
static u32 m4_irq0, persistent, gone_on_switch, seq_drain[MC], seq_defer[MC], drains[MC];
static u32 m4_imr, m4_irr, m4_tick, polls4, says, say_ev[64][4];
static u32 seq_unmask[16], seq_mask[16], seq_on[MC], seq_off[MC];
static u32 eoi_n, eoi_port[8], eoi_value[8];

static u32 k_count(void) { return k.n; }
static u32 k_bdf(u32 i) { return k.bdf[i]; }
static u32 k_line(u32 i) { return k.line[i]; }
static u32 k_running(u32 i) { return k.running[i]; }
static u32 k_live(u32 i) { return k.live[i]; }
static u32 k_isr(u32 i)
{
    k.isr_calls[i]++;
    if (k.live[i] && k.pending[i]) {
        k.pending[i] = 0;
        return 1;
    }
    return 0;
}
static int k_on(u32 i)
{
    k.on_calls[i]++;
    seq_on[i] = ++seq;
    if (k.refuse[i]) return -7;         /* USB_ERR_PARAM */
    k.live[i] = 1;
    if (gone_on_switch && i == 0) fns[1].present = 0;
    return 0;
}
static int k_off(u32 i)
{
    k.off_calls[i]++;
    seq_off[i] = ++seq;
    if (k.off_failures[i]) {
        k.off_failures[i]--;
        k.mask_owed[i] = 1;
        return -13;                   /* RDCU_E_FAILED */
    }
    k.mask_owed[i] = 0;
    k.live[i] = 0;
    return 0;
}
static int k_watch(u32 i, u32 claims)
{
    k.watch_calls[i]++;
    k.watch_claims[i] = claims;
    if (k.watch[i]) {
        k.live[i] = 0;                  /* the core's move: UsbControllerPolled's steps */
        return (int)k.watch[i];
    }
    return 0;
}
static void k_poll(void) { polls4++; }
static u32 k_in8(u32 port)
{
    if (port == 0x21) return m4_imr & 0xFF;
    if (port == 0xA1) return (m4_imr >> 8) & 0xFF;
    if (port == 0xA0) return (m4_irr >> 8) & 0xFF;     /* no other slave input in service */
    if (port == 0x20) return m4_irr & 0xFF;
    return 0xFF;
}
static void k_out8(u32 port, u32 v)
{
    u32 before = m4_imr, b;
    if (port == 0x21) m4_imr = (m4_imr & 0xFF00) | (v & 0xFF);
    else if (port == 0xA1) m4_imr = (m4_imr & 0x00FF) | ((v & 0xFF) << 8);
    else if (port == 0x20 || port == 0xA0) {
        if (v == 0x0A || v == 0x0B) return;
        if (eoi_n < 8) {
            eoi_port[eoi_n] = port;
            eoi_value[eoi_n] = v;
        }
        eoi_n++;
        return;
    }
    for (b = 0; b < 16; b++) {
        if ((before & (1u << b)) && !(m4_imr & (1u << b))) seq_unmask[b] = ++seq;
        if (!(before & (1u << b)) && (m4_imr & (1u << b))) seq_mask[b] = ++seq;
    }
}
static u32 k_tick(void) { return m4_tick; }
static u32 k_irq0(void) { return m4_irq0; }
static u32 k_mask_owed(u32 i) { return k.mask_owed[i]; }
static u32 k_drain(u32 i)
{
    u32 got = (fns[i + 1].cfg[6] & 8) != 0;
    check(k.live[i] || (fns[i + 1].cfg[5] & 4),
          "the drain runs in polling mode behind the gate, or serves an exclusive line");
    seq_drain[i] = ++seq;
    (void)k_isr(i);
    if (!(persistent & (1u << i))) fns[i + 1].cfg[6] &= (u8)~8;
    seq_defer[i] = ++seq;
    drains[i]++;
    return got;
}
static void k_say(u32 ev, u32 a, u32 b, u32 c)
{
    if (says < 64) {
        say_ev[says][0] = ev;
        say_ev[says][1] = a;
        say_ev[says][2] = b;
        say_ev[says][3] = c;
    }
    says++;
}
static void k_mask_expired(u32 i)
{
    k.live[i] = 0;
}

static const struct rdcu_irq_core kc = { k_count, k_bdf, k_line, k_running, k_live, k_isr, k_on, k_off, k_watch,
                                         k_poll, k_in8, k_out8, k_tick, k_say, &ops, k_irq0, k_mask_owed, k_drain,
                                         k_mask_expired };

static u32 said(u32 ev, u32 a)
{
    u32 i;
    for (i = 0; i < says && i < 64; i++)
        if (say_ev[i][0] == ev && say_ev[i][1] == a) return 1;
    return 0;
}

static struct rdcu_irq_block blk;
static struct rdcu_irq_state st;

/* the line asserted: a live controller on it with a cause pending */
static u32 asserted(u32 line)
{
    u32 i;
    for (i = 0; i < k.n; i++)
        if (k.line[i] == line && k.live[i] && k.pending[i]) return 1;
    return 0;
}

static u32 masked(u32 line) { return (m4_imr >> line) & 1; }

/* the call into the image as the shell's callcore makes it */
static u32 refuse_call;
static u32 m4_call(void *ctx, u32 line)
{
    (void)ctx;
    if (refuse_call) return RDCU_IC_REFUSED;
    return rdcu_irq_call(&st, &kc, line) ? RDCU_IC_CLAIMED : RDCU_IC_NOTOURS;
}

static struct rdcu_irq_stubin sin;

static u32 stub(u32 line)
{
    eoi_n = 0;
    return rdcu_irq_stub(&blk, &kc, line, &sin);
}

/* a world: controller 0 a UHCI at 00:05.0 on line 11, admitted by the table */
static void world4(u32 n)
{
    u32 i;
    memset(&k, 0, sizeof k);
    memset(&blk, 0, sizeof blk);
    memset(&sin, 0, sizeof sin);
    memset(&t, 0, sizeof t);
    blk.magic = RDCU_IRQ_MAGIC;
    sin.call = m4_call;
    m4_imr = 0x8EB8;                    /* the exclusive fixture starts masked */
    m4_tick = 100;
    m4_irq0 = 1234;
    pending_after_sample = opened_second = gone_on_close = stuck_closed = 0;
    persistent = gone_on_switch = gone_on_open = pending_on_open = read_after_open = seq_open = command_seq = 0;
    memset(drains, 0, sizeof drains);
    memset(seq_drain, 0, sizeof seq_drain);
    memset(seq_defer, 0, sizeof seq_defer);
    polls4 = says = seq = eoi_n = refuse_call = 0;
    memset(seq_unmask, 0, sizeof seq_unmask);
    memset(seq_mask, 0, sizeof seq_mask);
    memset(seq_on, 0, sizeof seq_on);
    memset(seq_off, 0, sizeof seq_off);
    k.n = n;
    for (i = 0; i < n; i++) {
        k.bdf[i] = (5 + i) << 3;
        k.line[i] = 11;
        k.running[i] = 1;
        t.hc[i].dev = (u8)(5 + i);
        t.hc[i].line = 11;
        t.hc[i].why = RDCU_IRQ_USED;
        t.hc[i].sharer = 0xFFFF;
    }
    t.nhc = n;
}

static void plan_hook(void)
{
    u32 i;
    rdcu_irq_plan(&st, &blk, &t, 1, &kc);
    for (i = 0; i < 16; i++)
        if (blk.wanted & (1u << i)) {
            blk.line[i].state = RDCU_IS_HOOKED;    /* the shell, before the first start */
            blk.line[i].vec = 1;
        }
}

static void exclusive_hold(void)
{
    struct rdcu_irq_line *line = &blk.line[11];

    world4(1);
    plan_hook();
    rdcu_irq_pass(&st, &kc, RDCU_IRQ_REARM_EXCLUSIVE);
    sin.unsafe = 1;
    k.pending[0] = 1;
    check(stub(11) == RDCU_IA_HOLD && masked(11), "DOS holds the live exclusive input");
    rdcu_irq_pass(&st, &kc, RDCU_IRQ_REARM_SHARED);
    check(k.off_calls[0] == 0 && k.live[0] && masked(11) && line->state == RDCU_IS_LIVE,
          "a held exclusive line keeps its controller's interrupt on");
    rdcu_irq_unhold(&st, &kc);
    check(k.isr_calls[0] != 0 && !k.pending[0] && line->held == 0 && !masked(11),
          "a held exclusive line is served before it is opened");
    check(st.claims[0] == 1 && st.unclaimed[11] == 0, "the service's claim counts for the line");

    k.pending[0] = 1;
    stub(11);
    fns[1].cfg[6] |= 8;                          /* the source asserts still, */
    persistent = 1;                              /* whatever is served */
    rdcu_irq_unhold(&st, &kc);
    check((line->held & RDCU_IH_DOS) && masked(11), "a source still asserted keeps the line masked");
    {
        u32 n = k.isr_calls[0];
        rdcu_irq_unhold(&st, &kc);
        check(k.isr_calls[0] == n, "an asserting source is served once a tick");
    }
    m4_tick = 0;                                  /* midnight: the BIOS's count starts again */
    rdcu_irq_unhold(&st, &kc);
    check(line->state == RDCU_IS_LIVE && (line->held & RDCU_IH_DOS), "midnight does not end a hold");
    m4_irq0 += RDCU_IRQ_HOLD_TICKS;
    m4_tick++;
    rdcu_irq_unhold(&st, &kc);
    check(line->state == RDCU_IS_GIVENUP && masked(11), "a source no service quiets is given up");
    fns[1].cfg[6] &= (u8)~8;
    persistent = 0;

    world4(1);
    plan_hook();
    rdcu_irq_pass(&st, &kc, RDCU_IRQ_REARM_EXCLUSIVE);
    sin.unsafe = 1;
    k.pending[0] = 1;
    stub(11);
    m4_irr = 1u << 11;                           /* a function with no status bit, asserting */
    rdcu_irq_unhold(&st, &kc);
    check((line->held & RDCU_IH_DOS) && masked(11), "a request at the PIC keeps the line masked");
    m4_irr = 0;
    m4_tick++;
    k.watch[0] = 1;                              /* the core's watchdog has moved it */
    rdcu_irq_unhold(&st, &kc);
    check((line->held & RDCU_IH_DOS) && masked(11), "a move not yet taken keeps the line masked");
    k.watch[0] = 0;
}

static void stage4(void)
{
    u32 i, r;

    /* the block's layout, which rdcuirqs.inc's equates follow */
    check(sizeof(struct rdcu_irq_line) == 32 && offsetof(struct rdcu_irq_block, line) == 16 &&
          offsetof(struct rdcu_irq_block, active) == 528 && offsetof(struct rdcu_irq_block, bdf) == 544 &&
          offsetof(struct rdcu_irq_block, gated) == 560 && offsetof(struct rdcu_irq_block, keep_cascade) == 576 &&
          offsetof(struct rdcu_irq_block, admitted_slots) == 580 &&
          offsetof(struct rdcu_irq_block, hold_gates) == 596 &&
          offsetof(struct rdcu_irq_block, stopped) == 612 && sizeof blk == 616, "the block matches the resident assembly offsets");
    check((u32)((char *)&blk.line[0].htick - (char *)&blk) == 16 + 28 &&
          (u32)((char *)&blk.line[1].old - (char *)&blk) == 16 + 32 + 4, "the line's fields at their offsets");

    /* the plan: nothing without the switch or without a block */
    world4(1);
    rdcu_irq_plan(&st, &blk, &t, 0, &kc);
    check(!st.on && blk.wanted == 0 && blk.line[11].state == RDCU_IS_OFF && !rdcu_irq_built(&st),
          "without /IRQ: no line wanted, RdcUsbUseInterrupts 0");
    rdcu_irq_plan(&st, NULL, &t, 1, &kc);
    check(!st.on && !rdcu_irq_built(&st), "without the shell's block: nothing");
    rdcu_irq_plan(&st, &blk, &t, 1, &kc);
    check(st.on && blk.wanted == 0x0800 && blk.line[11].state == RDCU_IS_WANTED && blk.line[11].ctl == 1 &&
          rdcu_irq_built(&st) && said(RDCU_IE_PLAN, 11), "with /IRQ: line 11 wanted, one controller, logged");
    t.hc[0].why = RDCU_IRQ_SHARED;
    memset(&blk, 0, sizeof blk);
    rdcu_irq_plan(&st, &blk, &t, 1, &kc);
    check(st.nadm == 0 && !rdcu_irq_built(&st), "a controller the table does not admit: no line");

    world4(2);
    t.hc[0].sharer = t.hc[1].sharer = 7u << 3;
    rdcu_irq_plan(&st, &blk, &t, 1, &kc);
    t.hc[0].why = RDCU_IRQ_SHARED;
    t.hc[1].line = 10;
    t.hc[1].sharer = 0xFFFF;
    rdcu_irq_plan(&st, &blk, &t, 1, &kc);
    check(blk.magic == RDCU_IRQ_MAGIC && st.nadm == 1 && st.adm[0] == 0x30 &&
          blk.bdf[0] == 0x30 && blk.bdf[1] == 0 && blk.wanted == (1u << 10) && !blk.shared &&
          blk.line[10].state == RDCU_IS_WANTED && blk.line[10].ctl == 1 && blk.admitted_slots[10] == 1 &&
          blk.line[11].state == RDCU_IS_OFF && !blk.line[11].ctl && !blk.admitted_slots[11],
          "planning twice before hook replaces the old resident admission data");
    rdcu_irq_plan(&st, &blk, &t, 1, &kc);
    check(blk.line[10].ctl == 1 && blk.admitted_slots[10] == 1,
          "repeating the same unhooked plan does not count controllers twice");
    rdcu_irq_plan(&st, &blk, &t, 0, &kc);
    check(!rdcu_irq_built(&st) && !blk.wanted && !blk.admitted_slots[10],
          "disabling an unhooked plan leaves the shell no vectors to hook");

    /* before the shell hooks the vector nothing is unmasked and nothing switched on */
    world4(1);
    rdcu_irq_plan(&st, &blk, &t, 1, &kc);
    rdcu_irq_pass(&st, &kc, 0);
    check(masked(11) && k.on_calls[0] == 0 && blk.line[11].state == RDCU_IS_WANTED,
          "a wanted line not yet hooked: left masked, no controller switched on");

    /* hooked: unmasked, then the controller switched on (record 0052, section 9.4) */
    blk.line[11].state = RDCU_IS_HOOKED;
    blk.line[11].vec = 1;
    rdcu_irq_pass(&st, &kc, 0);
    check(!masked(11) && k.live[0] && k.on_calls[0] == 1 && blk.line[11].state == RDCU_IS_LIVE &&
          seq_unmask[11] != 0 && seq_unmask[11] < seq_on[0], "hooked: the line unmasked, then its controller switched on");
    check(!masked(2) && !blk.casc, "the cascade, open as found, left alone");
    rdcu_irq_pass(&st, &kc, 0);
    check(k.on_calls[0] == 1, "switched on once");

    /* a clean interrupt */
    k.pending[0] = 1;
    r = stub(11);
    check(r == RDCU_IA_END && !k.pending[0] && polls4 == 1 && st.claims[0] == 1 && blk.line[11].taken == 1,
          "a clean interrupt: claimed, acknowledged, one deferred run");
    check(eoi_n == 2 && eoi_port[0] == 0xA0 && eoi_port[1] == 0x20, "its end of interrupt: the second PIC, then the first");
    check(!masked(11) && !blk.line[11].held, "the line left unmasked");

    /* not ours: chained, no end of interrupt */
    r = stub(11);
    check(r == RDCU_IA_CHAIN && eoi_n == 0 && blk.line[11].chained == 1 && st.unclaimed[11] == 1 && polls4 == 1,
          "not ours: chained, no end of interrupt, no deferred run, counted");
    k.pending[0] = 1;
    stub(11);
    check(st.unclaimed[11] == 0, "a claim clears the run of unclaimed calls");

    /* Held delivery resumes with a handler call after the PIC is unmasked. */
    for (i = 0; i < 4; i++) {
        static const u32 bit[4] = { RDCU_IH_REQ, RDCU_IH_DOS, RDCU_IH_ALLOW, RDCU_IH_REFUSED };
        static const char *const what[4] = { "a request loop between its calls", "DOS not safe",
                                             "the allowance spent", "the call refused" };
        char line[160];
        u32 ok;
        memset(&sin, 0, sizeof sin);
        sin.call = m4_call;
        sin.req = i == 0;
        sin.unsafe = i == 1;
        sin.spent = i == 2;
        refuse_call = i == 3;
        k.pending[0] = 1;
        r = stub(11);
        ok = r == RDCU_IA_HOLD && masked(11) && eoi_n == 2 && eoi_port[0] == 0xA0 && blk.line[11].held == bit[i] &&
             k.pending[0] && blk.line[11].htick == (m4_tick & 0xFFFF);
        sprintf(line, "held, %s: the line masked, ended (second PIC first), the cause kept", what[i]);
        check(ok, line);
        check(asserted(11) && masked(11), "the controller still asserting behind the mask: nothing arrives");
        refuse_call = 0;
        rdcu_irq_unhold(&st, &kc);
        if (i == 2) {
            check(masked(11) && blk.line[11].held == RDCU_IH_ALLOW, "held for the allowance: still masked in the same tick");
            m4_tick++;
            rdcu_irq_unhold(&st, &kc);
        }
        sprintf(line, "held, %s: unmasked after the poll", what[i]);
        check(!masked(11) && blk.line[11].held == 0, line);
        sin.req = sin.unsafe = sin.spent = 0;
        check(!k.pending[0], "the held cause acknowledged before the line opens");
        k.pending[0] = 1;
        check(stub(11) == RDCU_IA_END && !k.pending[0], "the resumed handler acknowledges the held cause");
    }
    memset(&sin, 0, sizeof sin);
    sin.call = m4_call;
    check(blk.line[11].refused == 1 && blk.line[11].holds == 4, "the refused call and the four holds counted");

    /* spurious interrupts on lines 7 and 15 */
    blk.line[7].state = RDCU_IS_LIVE;
    sin.isr1 = 0x00;
    r = stub(7);
    check(r == RDCU_IA_IRET && eoi_n == 0 && blk.line[7].spurious == 1 && blk.line[7].taken == 0,
          "line 7, in-service bit clear: no end of interrupt, not taken");
    blk.line[15].state = RDCU_IS_LIVE;
    sin.isr1 = 0x04;
    sin.isr2 = 0x00;
    r = stub(15);
    check(r == RDCU_IA_EOI1 && eoi_n == 1 && eoi_port[0] == 0x20 && blk.line[15].spurious == 1,
          "line 15, in-service bit clear: the end of interrupt to the first PIC only");
    sin.isr1 = sin.isr2 = 0;

    /* 2,000 unclaimed in a row: given up, masked, chained from then on, its controller moved to polling */
    for (i = 0; i < RDCU_IRQ_UNCLAIMED - 1; i++) stub(11);
    check(blk.line[11].state == RDCU_IS_LIVE && !masked(11), "1,999 unclaimed in a row: still delivered");
    stub(11);
    check(blk.line[11].state == RDCU_IS_GIVENUP && masked(11) && st.why[11] == RDCU_GU_UNCLAIMED &&
          said(RDCU_IE_GIVENUP, 11), "2,000 unclaimed in a row: given up, masked, logged");
    r = stub(11);
    check(r == RDCU_IA_CHAIN && eoi_n == 0, "a given-up line: only chained");
    check(k.live[0], "its controller live until the worker's pass");
    rdcu_irq_pass(&st, &kc, 0);
    check(!k.live[0] && k.off_calls[0] == 1 && said(RDCU_IE_OFF, 0), "the pass: UsbControllerPolled, logged");
    rdcu_irq_pass(&st, &kc, 0);
    check(k.off_calls[0] == 1 && k.on_calls[0] == 1 && masked(11), "nothing returns the line to interrupts");
    rdcu_irq_unhold(&st, &kc);
    check(masked(11), "nor does a poll");

    /* the switch on refused: the line masked again, given up */
    world4(1);
    k.refuse[0] = 1;
    plan_hook();
    rdcu_irq_pass(&st, &kc, 0);
    check(k.on_calls[0] == 1 && !k.live[0] && masked(11) && blk.line[11].state == RDCU_IS_GIVENUP &&
          st.why[11] == RDCU_GU_REFUSED && st.on_refused == 1, "the switch on refused: the line masked again, given up");

    /* two controllers of one type on two lines, one admitted and one not (record 0004,
       section 10, request 1): only the admitted one is switched on */
    world4(2);
    k.line[1] = 10;
    t.hc[1].line = 10;
    t.hc[1].why = RDCU_IRQ_SHARED;
    plan_hook();
    rdcu_irq_pass(&st, &kc, 0);
    check(k.live[0] && !k.live[1] && k.on_calls[1] == 0 && masked(10) && !masked(11),
          "two controllers of one type: the admitted one switched on, the other polled, its line left masked");

    /* two of this driver's controllers on one line, the table admitting one (the other with MSI on) */
    world4(2);
    t.hc[1].why = RDCU_IRQ_MSI;
    plan_hook();
    rdcu_irq_pass(&st, &kc, 0);
    check(k.live[0] && !k.live[1] && k.on_calls[1] == 0 && blk.line[11].ctl == 1,
          "a controller on an admitted line that the table does not admit: not switched on");

    /* two controllers of this driver on one line, one refusing: the line delivered for the other */
    world4(2);
    k.refuse[1] = 1;
    plan_hook();
    rdcu_irq_pass(&st, &kc, 0);
    check(k.live[0] && !k.live[1] && blk.line[11].state == RDCU_IS_LIVE && !masked(11),
          "two on a line, one refusing: delivered for the other");
    k.pending[0] = 1;
    r = stub(11);
    check(r == RDCU_IA_END && k.isr_calls[1] == 0, "the interrupt call asks live controllers only");

    /* both pending: both asked in one call, each acknowledging its own */
    world4(2);
    plan_hook();
    rdcu_irq_pass(&st, &kc, 0);
    k.pending[0] = k.pending[1] = 1;
    r = stub(11);
    check(r == RDCU_IA_END && !k.pending[0] && !k.pending[1] && st.claims[0] == 1 && st.claims[1] == 1 && polls4 == 1,
          "two pending on one line: both claimed in one call, one deferred run");

    /* the watchdog: the claims of the interrupt calls, not of the poll path */
    k.pending[0] = 1;
    sin.req = 1;
    stub(11);
    sin.req = 0;
    rdcu_irq_pass(&st, &kc, RDCU_IRQ_REARM_EXCLUSIVE);
    check(k.watch_calls[0] == 2 && k.watch_claims[0] == 1 && k.watch_claims[1] == 1,
          "UsbIrqWatch given the interrupt calls' claims, the poll path's not counted");
    rdcu_irq_unhold(&st, &kc);
    k.watch[0] = 1;                     /* USB_IRQ_UNROUTED */
    rdcu_irq_pass(&st, &kc, 0);
    check(!k.live[0] && k.live[1] && blk.line[11].state == RDCU_IS_LIVE && !masked(11) && said(RDCU_IE_MOVED, 0),
          "the watchdog moved one of two: the line still delivered for the other");
    k.watch[1] = 2;                     /* USB_IRQ_STORM */
    rdcu_irq_pass(&st, &kc, 0);
    check(!k.live[1] && blk.line[11].state == RDCU_IS_GIVENUP && masked(11) && st.why[11] == RDCU_GU_WATCH,
          "the watchdog moved the last: the line given up and masked");

    /* the stop and the start (APM, Windows' start and end) */
    world4(1);
    plan_hook();
    rdcu_irq_pass(&st, &kc, 0);
    blk.line[11].held = RDCU_IH_DOS;
    rdcu_irq_letgo(&st, &kc);
    check(masked(11) && blk.line[11].state == RDCU_IS_HANDED && blk.line[11].held == 0 && said(RDCU_IE_LETGO, 0x0800),
          "the stop: the line masked as found, handed over");
    k.pending[0] = 1;
    r = stub(11);
    check(r == RDCU_IA_CHAIN && eoi_n == 0, "handed over: the stub only chains");
    k.live[0] = 0;                      /* the core's stop: not live */
    rdcu_irq_retake(&st, &kc);
    check(blk.line[11].state == RDCU_IS_HOOKED && masked(11), "the start: hooked again, still masked");
    rdcu_irq_pass(&st, &kc, 0);
    check(!masked(11) && k.live[0] && k.on_calls[0] == 2 && seq_unmask[11] < seq_on[0],
          "the next pass: unmasked, then switched on again");
    rdcu_irq_letgo(&st, &kc);
    blk.line[11].vec = 0;               /* the vector no longer the stub's */
    rdcu_irq_retake(&st, &kc);
    check(blk.line[11].state == RDCU_IS_OFF && masked(11), "a vector no longer the stub's: the line not taken again");
    world4(1);
    plan_hook();
    rdcu_irq_pass(&st, &kc, 0);
    k.watch[0] = 1;
    rdcu_irq_pass(&st, &kc, 0);
    rdcu_irq_letgo(&st, &kc);
    check(blk.line[11].state == RDCU_IS_GIVENUP, "a given-up line stays given up across a stop");

    /* the cascade: a line of the second PIC with line 2 found masked */
    world4(1);
    m4_imr |= 0x0104;                   /* line 8 masked too, as a BIOS leaves it */
    plan_hook();
    rdcu_irq_pass(&st, &kc, 0);
    check(!masked(11) && !masked(2) && blk.casc == 1, "line 11 with the cascade masked: both unmasked");
    rdcu_irq_letgo(&st, &kc);
    check(masked(11) && masked(2) && blk.casc == 0, "let go: both masked again, as found");
    world4(1);
    m4_imr |= 0x0104;                   /* the cascade and line 8 masked as found */
    plan_hook();
    rdcu_irq_pass(&st, &kc, 0);
    m4_imr &= (u16)~0x0100;             /* the clock taken since: a BIOS wait may need it */
    rdcu_irq_letgo(&st, &kc);
    check(masked(11) && !masked(2) && blk.casc == 0, "let go: the cascade stays for a line opened since");
    world4(1);
    m4_imr |= 0x0004;                   /* the cascade masked with line 8 open already */
    m4_imr &= (u16)~0x0100;
    plan_hook();
    rdcu_irq_pass(&st, &kc, 0);
    rdcu_irq_letgo(&st, &kc);
    check(masked(11) && !masked(2) && blk.casc == 0, "let go: the cascade stays while line 8 is open");

    /* a line of the first PIC: its end of interrupt to the first PIC alone */
    world4(1);
    k.line[0] = 5;
    t.hc[0].line = 5;
    m4_imr |= 0x0020;
    plan_hook();
    rdcu_irq_pass(&st, &kc, 0);
    k.pending[0] = 1;
    r = stub(5);
    check(r == RDCU_IA_END && eoi_n == 1 && eoi_port[0] == 0x20 && !masked(2), "line 5: the end of interrupt to the first PIC only");
}

static void shared_plan(void)
{
    world();
    world4(2);
    add(5, 0, 0x0C0320, 1, 11, 1);
    add(6, 0, 0x0C0330, 1, 11, 1);
    add(7, 0, 0x070002, 1, 11, 1);
    t.hc[0].sharer = t.hc[1].sharer = 7u << 3;
    m4_imr |= 4;
    plan_hook();
}

static void shared_world(void)
{
    shared_plan();
    rdcu_irq_pass(&st, &kc, 0);
}

static u32 gave_up(u32 why, u32 count)
{
    u32 i;
    for (i = 0; i < says && i < 64; i++)
        if (say_ev[i][0] == RDCU_IE_GIVENUP && say_ev[i][1] == 11 &&
            say_ev[i][2] == why && say_ev[i][3] == count) return 1;
    return 0;
}

static u32 specific_slave_eoi(void)
{
    return eoi_n == 2 && eoi_port[0] == 0xA0 && eoi_value[0] == 0x63 &&
           eoi_port[1] == 0x20 && eoi_value[1] == 0x62;
}

static void shared_lines(void)
{
    u32 i;
    static const u32 reasons[] = { RDCU_GU_REQ, RDCU_GU_DOS, RDCU_GU_ALLOW, RDCU_GU_ENTRY };
    shared_world();
    check(blk.shared == (1u << 11) && blk.active[11] == 3 && blk.keep_cascade,
          "shared delivery records only the two switched-on RDC functions");
    check(!masked(11) && !masked(2) && !blk.casc, "shared delivery keeps the opened cascade");
    fns[3].cfg[6] = 8;
    sin.req = 1;
    for (i = 0; i <= RDCU_IRQ_UNCLAIMED; i++) stub(11);
    check(blk.line[11].chained == i && !eoi_n && !st.calls[11] && blk.line[11].state == RDCU_IS_LIVE,
          "foreign-only interrupts chain even in a request and do not spend the unclaimed limit");
    fns[1].cfg[6] = 8;
    fns[1].cfg[5] |= 4;
    check(stub(11) == RDCU_IA_CHAIN && blk.line[11].state == RDCU_IS_LIVE,
          "a pending RDC status with INTx disabled does not claim the line");
    fns[1].cfg[5] &= (u8)~4;
    sin.req = 0;
    k.pending[0] = 1;
    check(stub(11) == RDCU_IA_END && eoi_n == 2 && st.claimed[11] == 1,
          "RDC claim ends both PICs while the foreign cause remains pending");
    check(fns[3].cfg[6] == 8, "the USB claim leaves the foreign device pending");
    sin.req = 1;
    check(stub(11) == RDCU_IA_HOLD && specific_slave_eoi() && blk.line[11].state == RDCU_IS_HELD,
          "unsafe RDC assertion holds the line and ends the specific PIC inputs");
    check(!masked(11) && !masked(2) && (fns[1].cfg[5] & fns[2].cfg[5] & 4) && !(fns[3].cfg[5] & 4),
          "only RDC INTx is disabled while both PIC lines stay unmasked");
    check(cf8 == 0x80001234UL && !wide_writes && !status_writes && fns[1].cfg[6] == 8,
          "quieting restores CF8 and writes only the 16-bit command register");
    sin.unsafe = 1;
    check(stub(11) == RDCU_IA_CHAIN && !eoi_n && blk.line[11].holds == 1 && blk.line[11].htick == m4_irq0,
          "a simultaneous peer is redelivered while held without RDC EOI or a new deadline");
    m4_irq0 += 18;
    rdcu_irq_pass(&st, &kc, 0);
    check(!k.live[0] && !k.live[1] && st.why[11] == RDCU_GU_REQ && st.offs == 2,
          "the worker switches both quieted controllers to polling");
    rdcu_irq_letgo(&st, &kc);
    check(blk.line[11].vec && blk.keep_cascade,
          "image suspend keeps the stub and the shared cascade obligation");
    rdcu_irq_retake(&st, &kc);
    rdcu_irq_pass(&st, &kc, 0);
    check(blk.line[11].state == RDCU_IS_GIVENUP && stub(11) == RDCU_IA_CHAIN && !masked(11) && !masked(2),
          "give-up lasts across handoff and the foreign interrupt still chains");

    shared_world();
    rdcu_irq_letgo(&st, &kc);
    check(blk.line[11].state == RDCU_IS_HANDED && !masked(11) && !masked(2) && blk.gated[11] == 3,
          "handoff quiets RDC and leaves the shared path open");
    check(!k.live[0] && !k.live[1], "the core is in poll mode before handoff flushes storage");
    rdcu_irq_retake(&st, &kc);
    rdcu_irq_pass(&st, &kc, 0);
    check(blk.line[11].state == RDCU_IS_LIVE && !(fns[1].cfg[5] & 4) && !(fns[2].cfg[5] & 4),
          "retake reopens the INTx gates set by handoff");
    k.watch[0] = k.watch[1] = 1;
    rdcu_irq_pass(&st, &kc, 0);
    check(st.why[11] == RDCU_GU_WATCH && !masked(11) && (fns[1].cfg[5] & fns[2].cfg[5] & 4),
          "watchdog fallback quiets both pins without masking the shared PIC line");

    shared_world();
    fns[1].cfg[6] = 8;
    check(stub(11) == RDCU_IA_END && specific_slave_eoi(),
          "unclaimed RDC interrupt can be presented again while still live");
    for (i = 1; i < RDCU_IRQ_UNCLAIMED - 1; i++) stub(11);
    check(stub(11) == RDCU_IA_END && specific_slave_eoi(),
          "unclaimed limit ends the PIC service");
    check(st.why[11] == RDCU_GU_UNCLAIMED && !masked(11) && (fns[1].cfg[5] & fns[2].cfg[5] & 4),
          "unclaimed RDC assertions reach the bound and quiet both pins with the PIC open");
    rdcu_irq_pass(&st, &kc, 0);
    check(!k.live[0] && !k.live[1] && st.offs == 2,
          "the worker consumes the move owed by the image at the unclaimed bound");

    for (i = 0; i < sizeof reasons / sizeof reasons[0]; i++) {
        shared_world();
        fns[1].cfg[6] = 8;
        sin.req = i == 0;
        sin.unsafe = i == 1;
        sin.spent = i == 2;
        refuse_call = i == 3;
        check(stub(11) == RDCU_IA_HOLD && blk.line[11].held == (1u << i) &&
              blk.line[11].htick == m4_irq0 && blk.line[11].holds == 1 &&
              blk.gated[11] == 3 && blk.hold_gates[11] == 3 && specific_slave_eoi(),
              "each reason publishes one hold with the IRQ0 timestamp and HOLD gates");
        m4_irq0 += 18;
        rdcu_irq_pass(&st, &kc, 0);
        check(st.why[11] == reasons[i] && gave_up(reasons[i], 1),
              "worker logs the actual stub give-up cause and one event");
    }

    shared_plan();
    k.refuse[1] = 1;
    rdcu_irq_pass(&st, &kc, 0);
    sin.req = 1;
    fns[2].cfg[6] = 8;
    check(stub(11) == RDCU_IA_CHAIN && blk.active[11] == 1 && blk.admitted_slots[11] == 3,
          "the refused controller alone is outside the stub ownership test");
    fns[1].cfg[6] = fns[3].cfg[6] = 8;
    check(stub(11) == RDCU_IA_HOLD && specific_slave_eoi() && blk.gated[11] == 3 &&
          blk.hold_gates[11] == 3 && (fns[1].cfg[5] & fns[2].cfg[5] & 4),
          "stub hold gates even the refused admitted slot");
    m4_irq0 += 18;
    rdcu_irq_expire(&st, &kc);
    check(blk.line[11].state == RDCU_IS_GIVENUP && blk.gated[11] == 3 && k.live[0],
          "expiry commits before work context changes delivery");
    rdcu_irq_pass(&st, &kc, 0);
    check(blk.gated[11] == 3 && !blk.hold_gates[11] &&
          (fns[2].cfg[5] & 4) && !(fns[3].cfg[5] & 4),
          "permanent give-up makes the admitted gates HOST");

    shared_world();
    fns[1].present = 0;
    fns[2].cfg[6] = 8;
    sin.req = 1;
    check(stub(11) == RDCU_IA_HOLD && blk.line[11].state == RDCU_IS_HELD &&
          specific_slave_eoi() && blk.gated[11] == 2 && (fns[2].cfg[5] & 4) &&
          !wide_writes && !status_writes,
          "hold skips the absent first slot and gates the present slot");

    shared_plan();
    k.refuse[0] = k.refuse[1] = 1;
    fns[1].cfg[6] = fns[2].cfg[6] = fns[3].cfg[6] = 8;
    rdcu_irq_pass(&st, &kc, 0);
    check(!blk.active[11] && blk.gated[11] == 3 && (fns[1].cfg[5] & fns[2].cfg[5] & 4) &&
          !(fns[3].cfg[5] & 4) && !masked(11) && !masked(2) && gave_up(RDCU_GU_REFUSED, 2),
          "all switch-on refusals quiet admitted pins and leave the foreign path open");
    rdcu_irq_letgo(&st, &kc);
    fns[1].cfg[5] &= (u8)~4;           /* a power transition reset its PCI Command */
    rdcu_irq_retake(&st, &kc);
    check((fns[1].cfg[5] & 4) && blk.line[11].state == RDCU_IS_GIVENUP && blk.keep_cascade,
          "retake quiets reset pins even when none switched on and preserves the cascade");

    shared_world();
    rdcu_irq_letgo(&st, &kc);
    fns[1].present = 0;
    rdcu_irq_retake(&st, &kc);
    rdcu_irq_pass(&st, &kc, 0);
    check(blk.gated[11] == 1 && !wide_writes && !(fns[2].cfg[5] & 4),
          "an absent configuration read preserves its gate record without a PCI write");
    rdcu_irq_letgo(&st, &kc);
    fns[1].present = 1;
    rdcu_irq_retake(&st, &kc);
    rdcu_irq_pass(&st, &kc, 0);
    check(blk.gated[11] == 1 && (fns[1].cfg[5] & 4),
          "a subsequent retake keeps the returned function's HOST gate closed");

    shared_world();
    rdcu_irq_letgo(&st, &kc);
    rdcu_irq_retake(&st, &kc);
    gone_on_switch = 1;
    rdcu_irq_pass(&st, &kc, 0);
    check(blk.gated[11] == 3 && blk.hold_gates[11] == 3 && !wide_writes &&
          blk.line[11].state == RDCU_IS_HELD,
          "an absent function during reopen keeps its HOLD gate");

    shared_world();
    rdcu_irq_letgo(&st, &kc);
    rdcu_irq_retake(&st, &kc);
    gone_on_open = 2;
    rdcu_irq_pass(&st, &kc, 0);
    check(blk.gated[11] == 3 && blk.hold_gates[11] == 3 && (fns[1].cfg[5] & 4) &&
          !k.live[0] && !k.live[1] && blk.line[11].state == RDCU_IS_HELD,
          "failed final read rolls back the earlier open gate");

    shared_world();
    m4_imr |= (1u << 2) | (1u << 8) | (1u << 10);   /* a later owner remasked the cascade */
    blk.line[10].state = RDCU_IS_HOOKED;
    k.line[1] = 10;
    rdcu_irq_pass(&st, &kc, 0);
    check(!masked(2) && blk.casc && blk.keep_cascade,
          "later exclusive delivery records reopening the cascade");
    rdcu_irq_letgo(&st, &kc);
    check(masked(10) && masked(2) && !masked(11) && !blk.casc,
          "handoff restores the exclusive masks after shared slave delivery");
}

static void hold(u32 reason)
{
    sin.req = reason == RDCU_IH_REQ;
    sin.unsafe = reason == RDCU_IH_DOS;
    sin.spent = reason == RDCU_IH_ALLOW;
    refuse_call = reason == RDCU_IH_REFUSED;
    fns[1].cfg[6] = 8;
    stub(11);
}

static void hold_worker(u32 safe, u32 parked, u32 spent)
{
    if (parked) rdcu_irq_expire(&st, &kc);
    else rdcu_irq_pass(&st, &kc, safe && !spent);
}

static void failed_gate(void)
{
    struct rdcu_irq_line *L = &blk.line[11];
    u32 renewed, vanished, writes;
    for (renewed = 0; renewed < 2; renewed++) {
        for (vanished = 0; vanished < 2; vanished++) {
            shared_world();
            if (renewed) hold(RDCU_IH_DOS);
            fns[1].cfg[5] &= (u8)~4;
            fns[1].cfg[6] |= 8;
            sin.unsafe = 1;
            if (vanished) gone_on_close = 1;
            else fns[1].keeps = 0;
            check(stub(11) == RDCU_IA_CHAIN && !eoi_n && L->state == RDCU_IS_GIVENUP &&
                  L->held == RDCU_IH_GATE_FAILED && L->holds == renewed &&
                  !masked(11) && !masked(2) && cf8 == 0x80001234UL,
                  renewed ? "failed re-gate chains without an RDC EOI" : "failed first gate chains without an RDC EOI");
            writes = command_seq;
            check(stub(11) == RDCU_IA_CHAIN && !eoi_n && command_seq == writes,
                  "failed gate prevents another stub attempt");
            hold_worker(0, 1, 1);
            check(rdcu_irq_due(&st, &kc, 0) && k.live[0] && !drains[0],
                  "gate failure schedules polling without a safe hook");
            hold_worker(0, 0, 1);
            check(!k.live[0] && !k.live[1] && !blk.active[11] && !blk.hold_gates[11] &&
                  (fns[2].cfg[5] & 4) && gave_up(RDCU_GU_GATE, 1),
                  "work context moves a gate failure to polling");
        }
    }

    shared_world();
    hold(RDCU_IH_REQ);
    fns[1].keeps = 0;
    gone_on_open = 2;
    hold_worker(1, 0, 0);
    check(L->state == RDCU_IS_GIVENUP && !k.live[0] && !k.live[1] &&
          gave_up(RDCU_GU_GATE, 1), "a failed rollback gate gives up without another rearm");

    shared_world();
    fns[1].keeps = 0;
    hold(RDCU_IH_DOS);
    rdcu_irq_letgo(&st, &kc);
    check(L->state == RDCU_IS_GIVENUP && !k.live[0] && !k.live[1] &&
          gave_up(RDCU_GU_GATE, 1), "stop services a pending gate failure before flush");
}

static void hold_recovery(void)
{
    struct rdcu_irq_line *L = &blk.line[11];
    u32 start, i, writes;

    shared_world();
    st.unclaimed[11] = 19;
    hold(RDCU_IH_DOS);
    hold_worker(0, 0, 0);
    hold_worker(1, 1, 0);
    hold_worker(1, 0, 1);
    check(!drains[0] && L->state == RDCU_IS_HELD &&
          !rdcu_irq_due(&st, &kc, 0) && rdcu_irq_due(&st, &kc, 1),
          "hold work needs a safe hook, free work context and unspent allowance");
    check(rdcu_irq_held_slot(&st, 11, k.bdf[0]) && !rdcu_irq_held_slot(&st, 11, 7u << 3),
          "ordinary polling leaves the held slots to the bounded drain");
    pending_on_open = 1;
    hold_worker(1, 0, 0);
    check(seq_off[0] < seq_drain[0] && seq_drain[0] < seq_defer[0] &&
          seq_defer[0] < seq_on[0] && seq_on[0] < seq_open &&
          drains[0] == 1 && drains[1] == 1,
          "each core polls once in order before switch-on and reopen");
    check(!st.claims[0] && st.unclaimed[11] == 19 && cf8 == 0x80001234UL &&
          !wide_writes && !status_writes,
          "hold polling preserves claim counts and PCI access width and address");
    check(read_after_open && st.reasserted == 1, "PCI Interrupt Status is read after gate reopen");
    check(L->state == RDCU_IS_LIVE && !blk.gated[11] && !(fns[1].cfg[5] & 4) &&
          (fns[1].cfg[6] & 8), "a level at reopen leaves the pin open and LIVE");
    sin.unsafe = 0;
    k.pending[0] = 1;
    check(stub(11) == RDCU_IA_END && st.claimed[11] == 2, "reopened level is a normal RDC delivery");
    ++m4_irq0;
    hold(RDCU_IH_REQ);
    check(L->state == RDCU_IS_HELD && L->holds == 2 && L->htick == m4_irq0,
          "the next held delivery starts a fresh deadline");

    shared_world();
    hold(RDCU_IH_REQ);
    persistent = 2;
    fns[2].cfg[6] |= 8;
    hold_worker(1, 0, 0);
    check(drains[0] == 1 && drains[1] == 1 && L->state == RDCU_IS_HELD &&
          (fns[2].cfg[6] & 8) && (fns[1].cfg[5] & fns[2].cfg[5] & 4) && !seq_open,
          "pending status on the second core prevents opening either gate after both drains");

    shared_world();
    m4_irq0 = 0xFFFFFFFEUL;
    hold(RDCU_IH_ALLOW);
    hold_worker(1, 0, 0);
    check(!drains[0], "allowance hold waits through its initial IRQ0 tick");
    m4_irq0++;
    persistent = 1;
    for (i = 0; i < 8; i++) hold_worker(1, 0, 0);
    check(drains[0] == 1 && st.hold_attempts[11] == 1 && L->state == RDCU_IS_HELD && blk.gated[11] == 3,
          "rapid INT 28h entries attempt once per tick with persistent status");
    m4_irq0++;
    hold_worker(1, 0, 0);
    check(drains[0] == 2 && L->state == RDCU_IS_HELD && L->htick == 0xFFFFFFFEUL,
          "new IRQ0 tick permits another attempt across wrap");
    m4_irq0 = 15;
    hold_worker(1, 0, 0);
    check(drains[0] == 3 && L->state == RDCU_IS_HELD, "age 17 permits a final attempt");
    m4_irq0 = 16;
    hold_worker(1, 0, 0);
    check(drains[0] == 3 && L->state == RDCU_IS_GIVENUP && gave_up(RDCU_GU_ALLOW, 1),
          "age 18 expires before any drain");

    shared_world();
    hold(RDCU_IH_DOS);
    m4_irq0 += 19;
    hold_worker(1, 0, 0);
    check(!drains[0] && L->state == RDCU_IS_GIVENUP && gave_up(RDCU_GU_DOS, 1),
          "idle entry after expiry gives up before drain or rearm");
    check(!k.live[0] && !k.live[1] && !blk.hold_gates[11], "expiry keeps both gates and moves live cores to polling");
    rdcu_irq_letgo(&st, &kc);
    rdcu_irq_retake(&st, &kc);
    hold_worker(1, 0, 0);
    check(!drains[0] && !blk.hold_gates[11] && blk.gated[11] == 3 && (fns[1].cfg[5] & 4),
          "retake of GIVEN UP clears neither gate owner");

    shared_world();
    hold(RDCU_IH_REQ);
    m4_irq0 += 18;
    hold_worker(0, 1, 1);
    check(L->state == RDCU_IS_GIVENUP && !drains[0] && k.live[0] && st.owed[11],
          "parked, unsafe worker entry expires before checking permission");
    hold_worker(0, 0, 1);
    check(!st.owed[11] && !k.live[0] && !k.live[1], "first work context consumes expiry fallback");

    shared_world();
    hold(RDCU_IH_REQ);
    start = L->htick;
    k.refuse[1] = 1;
    hold_worker(1, 0, 0);
    check(!k.live[0] && !k.live[1] && L->state == RDCU_IS_HELD &&
          L->htick == start && blk.hold_gates[11] == 3 && (fns[1].cfg[5] & fns[2].cfg[5] & 4),
          "partial refusal rolls back both cores and keeps the original deadline");
    m4_irq0 += 18;
    hold_worker(1, 0, 0);
    check(L->state == RDCU_IS_GIVENUP && gave_up(RDCU_GU_REQ, 1) && drains[0] == 1,
          "partial refusal cannot extend the deadline");

    shared_world();
    hold(RDCU_IH_REQ);
    k.refuse[0] = k.refuse[1] = 1;
    hold_worker(1, 0, 0);
    check(L->state == RDCU_IS_GIVENUP && gave_up(RDCU_GU_REFUSED, 2) &&
          (fns[1].cfg[5] & fns[2].cfg[5] & 4), "all rearm refusals give up");

    shared_world();
    hold(RDCU_IH_REQ);
    k.watch[0] = 1;
    hold_worker(1, 0, 0);
    check(!k.live[0] && k.live[1] && !drains[0] && drains[1] == 1 &&
          blk.active[11] == 2 && !blk.hold_gates[11] && (fns[1].cfg[5] & 4) && !(fns[2].cfg[5] & 4),
          "a held core's watchdog move is recorded and excluded from rearm");
    shared_world();
    hold(RDCU_IH_REQ);
    k.watch[0] = k.watch[1] = 1;
    hold_worker(1, 0, 0);
    check(!drains[0] && gave_up(RDCU_GU_WATCH, 1), "all held cores moved by the watchdog give up");

    for (i = 1; i <= 2; i++) {
        shared_world();
        /* APM 5307h state 1 (standby) and state 2 (suspend) share this stop. */
        hold(RDCU_IH_DOS);
        blk.hold_gates[11] = 1;        /* slot 1 already carries a HOST gate */
        writes = command_seq;
        rdcu_irq_letgo(&st, &kc);
        check(L->state == RDCU_IS_HANDED && !L->held && !L->htick && !drains[0] &&
              !k.live[0] && !k.live[1] && command_seq == writes &&
              !masked(11) && !masked(2) && blk.keep_cascade,
              i == 1 ? "APM standby hands HELD over before polling or reopen" :
                       "APM suspend hands HELD over before polling or reopen");
        fns[1].cfg[6] = 0;             /* core halted */
        rdcu_irq_stopped(&st, &kc, 1);
        m4_irq0 += 18;
        rdcu_irq_before_start(&st, &kc);
        rdcu_irq_retake(&st, &kc);
        hold_worker(0, 0, 0);
        check(L->state == RDCU_IS_LIVE && blk.active[11] == 1 && blk.gated[11] == 2 &&
              !blk.hold_gates[11] && !(fns[1].cfg[5] & 4) && (fns[2].cfg[5] & 4) &&
              !k.live[1], "retake reopens HOLD and keeps HOST gated and outside live delivery");
    }

    shared_world();
    hold(RDCU_IH_REQ);
    start = L->htick;
    fns[2].cfg[5] &= (u8)~4;
    fns[2].cfg[6] |= 8;
    m4_irq0++;
    check(stub(11) == RDCU_IA_END && specific_slave_eoi() && (fns[2].cfg[5] & 4) &&
          L->state == RDCU_IS_HELD && L->holds == 1 && L->htick == start,
          "an RDC pin reasserting during HELD is gated without renewing the hold");

    shared_world();
    hold(RDCU_IH_DOS);
    pending_after_sample = 1;
    hold_worker(1, 0, 0);
    sin.unsafe = 0;
    k.pending[0] = 1;
    check(L->state == RDCU_IS_LIVE && !(fns[1].cfg[5] & 4) && !st.reasserted &&
          (fns[1].cfg[6] & 8) && stub(11) == RDCU_IA_END && st.claimed[11] == 2,
          "an assertion after the final sample delivers normally");

    shared_world();
    for (i = 1; i < RDCU_IRQ_HOLD_LIMIT; i++) {
        hold(RDCU_IH_DOS);
        fns[1].cfg[6] = 0;                       /* the cause gone: nothing to serve */
        hold_worker(1, 0, 0);
        m4_irq0++;
    }
    check(L->state == RDCU_IS_LIVE && st.unholds == 7 && !(fns[1].cfg[5] & 4),
          "the first seven consecutive holds can reopen");
    hold(RDCU_IH_DOS);
    fns[1].cfg[6] = 0;
    hold_worker(1, 0, 0);
    check(L->state == RDCU_IS_GIVENUP && drains[0] == 7 && (fns[1].cfg[5] & fns[2].cfg[5] & 4),
          "eight consecutive holds give up before another drain");

    shared_world();
    L->holds = RDCU_IRQ_HOLD_LIMIT - 2;
    hold(RDCU_IH_DOS);
    fns[3].cfg[6] |= 8;
    check(stub(11) == RDCU_IA_CHAIN && L->holds == RDCU_IRQ_HOLD_LIMIT - 1 && !st.last_claim_hold[11],
          "peer delivery preserves the hold budget");
    fns[1].cfg[6] = 0;
    hold_worker(1, 0, 0);
    check(L->state == RDCU_IS_LIVE && drains[0] == 1 && !st.last_claim_hold[11],
          "polling preserves the hold budget");
    m4_irq0 += 100;
    hold_worker(0, 0, 0);
    check(!st.last_claim_hold[11], "elapsed time preserves the hold budget");
    hold(RDCU_IH_DOS);
    fns[1].cfg[6] = 0;
    hold_worker(1, 0, 0);
    check(L->state == RDCU_IS_GIVENUP && drains[0] == 1,
          "peer delivery, polling and elapsed time leave the eighth hold final");

    shared_world();
    for (i = 0; i < 2 * RDCU_IRQ_HOLD_LIMIT; i++) {
        hold(RDCU_IH_DOS);
        hold_worker(1, 0, 0);
        m4_irq0++;
    }
    check(L->state == RDCU_IS_LIVE && st.last_claim_hold[11] == L->holds,
          "holds whose interrupt is served at a poll do not end the line");

    shared_world();
    for (i = 0; i < 2 * RDCU_IRQ_HOLD_LIMIT; i++) {
        hold(RDCU_IH_DOS);
        fns[1].cfg[6] = 0;                       /* a core told polled answers no claim; */
        k.pending[0] = 1;                        /* its live entry does */
        hold_worker(1, 0, 0);
        m4_irq0++;
    }
    check(L->state == RDCU_IS_LIVE, "the live entry's claim counts before delivery is switched off");

    shared_world();
    L->holds = RDCU_IRQ_HOLD_LIMIT - 1;
    rdcu_irq_letgo(&st, &kc);
    rdcu_irq_stopped(&st, &kc, 1);
    rdcu_irq_before_start(&st, &kc);
    rdcu_irq_retake(&st, &kc);
    hold_worker(0, 0, 0);
    hold(RDCU_IH_DOS);
    hold_worker(1, 0, 0);
    check(L->state == RDCU_IS_GIVENUP && drains[0] == 1, "retake does not renew the cumulative hold budget");

    shared_world();
    hold(RDCU_IH_REQ);
    rdcu_irq_letgo(&st, &kc);
    rdcu_irq_stopped(&st, &kc, 0);
    check(L->state == RDCU_IS_HANDED && !blk.hold_gates[11] && blk.gated[11] == 3 &&
          (fns[1].cfg[5] & fns[2].cfg[5] & 4), "an unproven stop leaves both gates closed as HOST");

    shared_world();
    hold(RDCU_IH_REQ);
    rdcu_irq_letgo(&st, &kc);
    stuck_closed = 1;
    gone_on_open = 2;
    rdcu_irq_stopped(&st, &kc, 1);
    check(!blk.hold_gates[11] && blk.gated[11] == 3 && (fns[1].cfg[5] & 4) && !fns[2].present,
          "stop retains HOST ownership when a gate cannot be cleared or read");
    fns[2].present = 1;
    rdcu_irq_before_start(&st, &kc);
    rdcu_irq_retake(&st, &kc);
    hold_worker(0, 0, 0);
    check(!blk.active[11] && !blk.hold_gates[11] && (fns[1].cfg[5] & fns[2].cfg[5] & 4),
          "retake leaves both unverified stop gates outside live delivery");

    shared_world();
    L->holds = RDCU_IRQ_HOLD_LIMIT - 1;
    fns[1].cfg[6] = 8;
    k.pending[0] = 1;
    stub(11);
    hold(RDCU_IH_DOS);
    hold_worker(1, 0, 0);
    check(L->state == RDCU_IS_LIVE && drains[0] == 1, "an IRQ claim resets the cumulative hold bound");

    shared_world();
    rdcu_irq_letgo(&st, &kc);
    rdcu_irq_stopped(&st, &kc, 1);
    fns[1].cfg[5] |= 4;                 /* the other host closed the relinquished gate */
    rdcu_irq_before_start(&st, &kc);
    fns[1].cfg[5] &= (u8)~4;           /* simulate a reset during controller start */
    rdcu_irq_retake(&st, &kc);
    hold_worker(0, 0, 0);
    check(L->state == RDCU_IS_LIVE && blk.active[11] == 2 && blk.gated[11] == 1 &&
          !blk.hold_gates[11] && !k.live[0] && (fns[1].cfg[5] & 4) && !(fns[2].cfg[5] & 4),
          "retake recognizes an external gate and reapplies it after start");

    for (i = 0; i < 2; i++) {
        shared_world();
        hold(RDCU_IH_REQ);
        rdcu_irq_letgo(&st, &kc);
        rdcu_irq_stopped(&st, &kc, 1);
        sin.req = 0;
        rdcu_irq_before_start(&st, &kc);
        fns[1].cfg[6] |= 8;             /* pending status left by startup */
        rdcu_irq_retake(&st, &kc);
        says = 0;
        persistent = i;
        hold_worker(0, 0, 0);
        check(drains[0] == 1 && seq_defer[0] < seq_on[0] && !st.claimed[11],
              "first retake drains startup status behind its gate before switch-on");
        if (i) {
            check(L->state == RDCU_IS_HELD && L->holds == 2 && blk.hold_gates[11] == 3 &&
                  !said(RDCU_IE_LIVE, 11), "persistent startup status keeps retake held");
            persistent = 0;
            m4_irq0++;
            hold_worker(1, 0, 0);
        }
        check(L->state == RDCU_IS_LIVE && !(fns[1].cfg[5] & 4) &&
              !blk.hold_gates[11] && !masked(11) && !masked(2) && said(RDCU_IE_LIVE, 11),
              i ? "retake logs delivery after a bounded retry" :
                  "retake from HELD delivers after draining startup status");
    }

    shared_world();
    rdcu_irq_letgo(&st, &kc);
    rdcu_irq_stopped(&st, &kc, 1);
    rdcu_irq_before_start(&st, &kc);
    rdcu_irq_retake(&st, &kc);
    k.refuse[1] = 1;
    hold_worker(0, 0, 0);
    check(L->state == RDCU_IS_HELD && L->htick == m4_irq0 && !k.live[0] && !k.live[1] &&
          (fns[1].cfg[5] & fns[2].cfg[5] & 4), "partial retake stays gated with a fresh deadline");
    m4_irq0 += 18;
    hold_worker(1, 0, 0);
    check(L->state == RDCU_IS_GIVENUP && drains[0] == 1 && gave_up(RDCU_GU_ENTRY, 1),
          "partial retake expires before a late drain");

}

static void start_mask_proof(void)
{
    struct rdcu_irq_line *L = &blk.line[11];
    u32 off, logged;

    world4(1);
    plan_hook();
    rdcu_irq_before_start(&st, &kc);
    k.live[0] = k.off_failures[0] = 1;
    (void)k_off(0);                     /* the first NONE after LINE start */
    rdcu_irq_pass(&st, &kc, 0);
    check(L->state == RDCU_IS_OWED && !masked(11) && !masked(2) && k.live[0],
          "failed startup NONE opens the exclusive input for service");
    k.pending[0] = 1;
    check(stub(11) == RDCU_IA_END && !k.pending[0] && k.isr_calls[0] == 1 && eoi_n == 2,
          "an exclusive startup OWED delivery serves the controller");
    m4_irq0++;
    rdcu_irq_pass(&st, &kc, 0);
    check(L->state == RDCU_IS_HOOKED && !k.live[0] && !k.mask_owed[0] && !k.on_calls[0],
          "exclusive startup proof returns OWED to HOOKED");
    rdcu_irq_pass(&st, &kc, 0);
    check(L->state == RDCU_IS_LIVE && k.live[0] && !masked(11),
          "exclusive startup proof permits the next pass to switch LINE on");

    world4(1);
    plan_hook();
    k.live[0] = 1;
    k.off_failures[0] = 100;
    (void)k_off(0);
    rdcu_irq_pass(&st, &kc, 0);
    m4_irq0 += 35;
    rdcu_irq_pass(&st, &kc, 0);
    off = k.off_calls[0];
    logged = says;
    check(!masked(11) && off == 2, "exclusive startup retries before the last tick of the mask window");
    m4_irq0++;
    rdcu_irq_pass(&st, &kc, 0);
    check(masked(11) && L->state == RDCU_IS_OWED && L->vec &&
          says >= logged + 1 && say_ev[logged][0] == RDCU_IE_OWED,
          "exclusive startup expiry masks and logs");
    check(!k.live[0] && k.off_calls[0] == off + 1,
          "exclusive startup expiry contains the source after one final NONE");
    m4_irq0++;
    rdcu_irq_pass(&st, &kc, 0);
    check(k.off_calls[0] == off + 1, "exclusive startup expiry ends background retries");
    check(stub(11) == RDCU_IA_CHAIN && !rdcu_irq_call(&st, &kc, 11) && !k.isr_calls[0],
          "the contained exclusive OWED handler chains");

    world4(1);
    plan_hook();
    k.live[0] = 1;
    k.off_failures[0] = 100;
    (void)k_off(0);
    rdcu_irq_pass(&st, &kc, 0);
    rdcu_irq_quiet(&st, &kc);
    k.pending[0] = 1;
    check(masked(11) && stub(11) == RDCU_IA_CHAIN && !rdcu_irq_call(&st, &kc, 11) && !k.isr_calls[0],
          "quiet withdraws exclusive OWED admission before the stop");
    m4_irq0++;
    rdcu_irq_pass(&st, &kc, 0);
    check(masked(11) && L->state == RDCU_IS_OWED, "an exclusive retry cannot reopen a quieted line");

    shared_plan();
    m4_imr &= ~((1u << 11) | (1u << 2));   /* the peer already uses the slave input */
    rdcu_irq_before_start(&st, &kc);
    k.live[0] = k.off_failures[0] = 1;
    (void)k_off(0);
    rdcu_irq_pass(&st, &kc, 0);
    check(L->state == RDCU_IS_OWED && !masked(11) && (fns[1].cfg[5] & 4),
          "failed shared startup NONE keeps the PIC open and the PCI gate closed");
    fns[1].cfg[6] |= 8;
    k.pending[0] = 1;
    check(stub(11) == RDCU_IA_CHAIN && !k.isr_calls[0] && !eoi_n,
          "shared startup OWED chains while the RDC pin is gated");
    fns[1].cfg[5] &= (u8)~4;
    check(stub(11) == RDCU_IA_END && !k.pending[0] && k.isr_calls[0] == 1,
          "shared startup OWED serves an uncontained RDC assertion");
    fns[1].cfg[5] |= 4;                /* restore the startup gate for rearm */
    m4_irq0++;
    rdcu_irq_pass(&st, &kc, 0);
    check(L->state == RDCU_IS_HOOKED && !k.live[0] && (fns[1].cfg[5] & 4),
          "shared startup proof returns OWED to HOOKED behind the gate");
    rdcu_irq_pass(&st, &kc, 0);
    check(L->state == RDCU_IS_LIVE && k.live[0] && !masked(11) && !(fns[1].cfg[5] & 4),
          "shared startup proof rearms LINE and reopens the HOLD gate");
    fns[1].cfg[6] |= 8;
    k.pending[0] = 1;
    check(stub(11) == RDCU_IA_END && !k.pending[0],
          "the rearmed shared stub serves a fresh controller interrupt");
}

static void mask_proof(void)
{
    u32 off;
    world4(1);
    plan_hook();
    rdcu_irq_pass(&st, &kc, 0);
    k.off_failures[0] = 1;
    rdcu_irq_letgo(&st, &kc);
    check(blk.line[11].state == RDCU_IS_OWED && blk.line[11].vec && masked(11) &&
          k.live[0] && said(RDCU_IE_OWED, 11), "failed NONE keeps the exclusive vector behind the PIC mask");
    off = k.off_calls[0];
    rdcu_irq_pass(&st, &kc, 0);
    check(k.off_calls[0] == off, "owed mask retries at most once per IRQ0 tick");
    m4_irq0++;
    check(rdcu_irq_due(&st, &kc, 0), "the poll worker is due on the next IRQ0 tick");
    rdcu_irq_pass(&st, &kc, 0);
    check(blk.line[11].state == RDCU_IS_HANDED && !k.live[0], "successful retry permits hand-over");

    shared_plan();
    rdcu_irq_pass(&st, &kc, 0);
    k.off_failures[0] = 100;
    rdcu_irq_letgo(&st, &kc);
    rdcu_irq_stopped(&st, &kc, 1);
    check(blk.line[11].state == RDCU_IS_OWED && blk.line[11].vec && !masked(11) &&
          (fns[1].cfg[5] & 4) && !(blk.stopped & (1u << 11)),
          "APM with a mask owed keeps the shared gate closed and the vector connected");
    m4_irq0 += 37;
    off = k.off_calls[0];
    rdcu_irq_pass(&st, &kc, 0);
    check(k.off_calls[0] == off && !rdcu_irq_due(&st, &kc, 0), "the owed mask retry interval ends");

    shared_plan();
    rdcu_irq_pass(&st, &kc, 0);
    blk.casc = 1;                     /* another slave line opened IRQ2 for DOS */
    m4_imr |= 0x0100;                 /* line 8 masked, as a BIOS leaves it */
    fns[1].keeps = 0;                  /* refuse to latch Command bit 10 after admission */
    k.off_failures[0] = 2;
    rdcu_irq_letgo(&st, &kc);
    check(blk.line[11].state == RDCU_IS_OWED && blk.line[11].vec && !masked(11) &&
          !(blk.gated[11] & 1) && !(fns[1].cfg[5] & 4),
          "a refused shared PCI write leaves the vector and PIC open without claiming gate proof");
    fns[1].cfg[6] |= 8;
    k.pending[0] = 1;
    check(stub(11) == RDCU_IA_END && !k.pending[0] && blk.line[11].state == RDCU_IS_OWED,
          "the retained handler can still acknowledge a controller behind a refused PCI gate");
    k.pending[0] = 1;
    refuse_call = 1;
    check(stub(11) == RDCU_IA_CHAIN && !eoi_n && k.pending[0] && blk.line[11].state == RDCU_IS_OWED,
          "an unserviceable owed assertion chains without an RDC EOI");
    m4_irq0 += RDCU_IRQ_HOLD_TICKS - 1;
    rdcu_irq_expire(&st, &kc);
    check(!masked(11), "a shared input with an uncontained source is left open before the bound");
    m4_irq0++;
    rdcu_irq_expire(&st, &kc);
    check(masked(11) && blk.line[11].vec && blk.line[11].state == RDCU_IS_OWED,
          "an uncontained shared source masks the PIC at the bound and keeps its stub");
    check(masked(2) && !blk.casc, "letgo leaves the driver's cascade masked");
    k.off_failures[0] = 0;
    rdcu_irq_stopped(&st, &kc, 1);
    check(!masked(11) && blk.line[11].state == RDCU_IS_HANDED && (blk.stopped & (1u << 11)),
          "a successful stop proof reopens the shared input");
    check(masked(2) && !blk.casc, "a successful stop proof keeps IRQ2 masked");

    shared_plan();
    fns[1].keeps = 0;
    k_out8(0xA1, k_in8(0xA1) & ~8u);
    rdcu_irq_before_start(&st, &kc);
    check(!rdcu_irq_start_line(&st, 11, blk.bdf[0]) && rdcu_irq_start_line(&st, 11, blk.bdf[1]) &&
          !(fns[1].cfg[5] & 4) && (fns[2].cfg[5] & 4) && !masked(11),
          "first shared start requires the proved PCI gate for each admitted function");

    world4(1);
    plan_hook();
    k_out8(0xA1, k_in8(0xA1) & ~8u);
    rdcu_irq_before_start(&st, &kc);
    check(masked(11) && rdcu_irq_start_line(&st, 11, blk.bdf[0]),
          "the first exclusive start keeps the connected PIC input masked");
    blk.line[11].vec = 0;
    check(!rdcu_irq_start_line(&st, 11, blk.bdf[0]), "a planned line without a stub cannot use LINE");
}

/* Record 0010, section 22.4: the exclusive line DOS names in the offer */
static void offer_lines(void)
{
    u32 i, a = 5 << 3, b = 6 << 3;

    world4(2);
    t.hc[0].pin = t.hc[1].pin = 1;
    t.hc[0].vector = t.hc[1].vector = 0xF000FF53UL;
    plan_hook();
    blk.line[11].state = RDCU_IS_HANDED;   /* the stop let it go, masked as found */
    vec[0x73] = 0x12340100UL;               /* line 11's vector enters the shell first */
    check(rdcu_irq_offer_line(&st, &t, &kc, a, 0x1234, vec[0x73]) == 11 &&
          rdcu_irq_offer_line(&st, &t, &kc, b, 0x1234, vec[0x73]) == 11,
          "an exclusive line handed over masked is offered for each controller on it");
    check(!rdcu_irq_offer_line(&st, &t, &kc, 7 << 3, 0x1234, vec[0x73]), "a function stage 4 did not admit names no line");
    check(!rdcu_irq_offer_line(&st, &t, &kc, a, 0x1235, vec[0x73]), "a vector another owner took after DOS is not offered");
    {
        /* below our stub: a program's, an option ROM's, the high memory area's, the BIOS's */
        static const u32 found[] = { 0x02000100UL, 0xC8000003UL, 0xEFFF000FUL, 0xFFFF0010UL };
        u32 bios = t.hc[0].vector;
        for (i = 0; i < 4; i++) {
            t.hc[0].vector = found[i];
            check(!rdcu_irq_offer_line(&st, &t, &kc, a, 0x1234, vec[0x73]), "a line a program's handler was found on is not offered");
        }
        t.hc[0].vector = 0xF0000000UL;
        check(rdcu_irq_offer_line(&st, &t, &kc, a, 0x1234, vec[0x73]) == 11, "the BIOS's own handler is no other owner");
        t.hc[0].vector = bios;
    }
    {
        /* MS-DOS's own stacks, put on the vector after CONFIG.SYS: a block of type S at 51h */
        static u8 low[0x700];
        u32 ours = vec[0x73], theirs = 0x00510020UL;
        u8 *head = low + 0x500, *entry = low + 0x530;
        head[0] = 'S';
        head[1] = 0x51;
        head[3] = 14;
        entry[0] = 0xEB;
        entry[1] = 0x10;
        for (i = 0; i < 4; i++) entry[2 + i] = (u8)(ours >> (8 * i));
        entry[6] = 0x4B;
        entry[7] = 0x42;
        check(rdcu_irq_offer_line(&st, &t, &kc, a, 0x1234, rdcu_irq_below_stacks(low, theirs)) == 11,
              "a line under DOS's own stacks is offered");
        entry[5] ^= 1;
        check(!rdcu_irq_offer_line(&st, &t, &kc, a, 0x1234, rdcu_irq_below_stacks(low, theirs)),
              "another handler below DOS's stacks is not offered");
        entry[5] ^= 1;
        head[0] = 'D';
        check(rdcu_irq_below_stacks(low, theirs) == theirs, "a device driver's handler is not DOS's stacks");
        head[0] = 'S';
        head[1] ^= 1;
        check(rdcu_irq_below_stacks(low, theirs) == theirs, "a paragraph that does not name the handler's segment is no block of DOS's");
        head[1] ^= 1;
        head[3] = 3;
        check(rdcu_irq_below_stacks(low, theirs) == theirs, "a handler past the end of the block is not DOS's stacks");
        head[3] = 14;
        entry[7] ^= 1;
        check(rdcu_irq_below_stacks(low, theirs) == theirs, "a handler without the shared handler's mark names no other");
        entry[7] ^= 1;
        check(rdcu_irq_below_stacks(low, 0x00500000UL) == 0x00500000UL, "no block lies below DOS's first one");
    }
    m4_imr &= ~(1u << 11);
    check(!rdcu_irq_offer_line(&st, &t, &kc, a, 0x1234, vec[0x73]), "a line the PIC reads unmasked is not offered");
    m4_imr |= 1u << 11;
    blk.shared |= 1u << 11;
    check(!rdcu_irq_offer_line(&st, &t, &kc, a, 0x1234, vec[0x73]), "a line with a foreign PCI function is not offered");
    blk.shared &= ~(1u << 11);
    t.hc[1].why = RDCU_IRQ_MSI;
    check(!rdcu_irq_offer_line(&st, &t, &kc, a, 0x1234, vec[0x73]),
          "a line with a controller of the table stage 4 did not admit is not offered");
    t.hc[1].why = RDCU_IRQ_USED;
    t.more = 1;
    check(!rdcu_irq_offer_line(&st, &t, &kc, a, 0x1234, vec[0x73]), "a table with unlisted controllers offers no line");
    t.more = 0;
    blk.line[11].state = RDCU_IS_OWED;
    check(!rdcu_irq_offer_line(&st, &t, &kc, a, 0x1234, vec[0x73]), "a line not handed over is not offered");
    blk.line[11].state = RDCU_IS_HANDED;
    blk.line[11].vec = 0;
    check(!rdcu_irq_offer_line(&st, &t, &kc, a, 0x1234, vec[0x73]), "a line whose stub left the vector is not offered");
    blk.line[11].vec = 1;
    st.on = 0;
    check(!rdcu_irq_offer_line(&st, &t, &kc, a, 0x1234, vec[0x73]), "no line is offered without /IRQ");
    st.on = 1;
    check(rdcu_irq_offer_line(&st, &t, &kc, a, 0x1234, vec[0x73]) == 11, "the restored line is offered again");
    vec[0x73] = 0xF000FF53UL;
}

int main(void)
{
    struct fn *f;
    u32 i;

    offer_lines();
    start_mask_proof();
    mask_proof();
    exclusive_hold();

    /* an EHCI alone on a masked level line */
    world();
    add(3, 0, 0x0C0320, 4, 10, 1);
    one("an EHCI alone on line 10", RDCU_IRQ_USED);
    check(t.hc[0].keeps_intx == 1 && t.hc[0].line == 10 && t.hc[0].pin == 4 && t.hc[0].masked == 1 &&
          t.hc[0].level == 1 && t.hc[0].command == 0x0107 && t.hc[0].sharer == 0xFFFF && t.hc[0].ours == 0,
          "its line, pin, mask, level, command and no sharer as the model has them");

    /* a function that does not keep INTx disable is still listed as usable: the line is its own */
    world();
    add(3, 0, 0x0C0300, 4, 11, 0);
    one("a UHCI without INTx disable alone on line 11", RDCU_IRQ_USED);
    check(t.hc[0].keeps_intx == 0, "INTx disable read as not kept");

    /* each reason, one at a time */
    world();
    add(3, 0, 0x0C0320, 0, 10, 1);
    one("no pin", RDCU_IRQ_NOPIN);
    world();
    add(3, 0, 0x0C0320, 1, 0, 1);
    one("line 0", RDCU_IRQ_NOLINE);
    world();
    add(3, 0, 0x0C0320, 1, 0xFF, 1);
    one("line FFh", RDCU_IRQ_NOLINE);
    world();
    add(3, 0, 0x0C0320, 1, 2, 1);
    one("line 2", RDCU_IRQ_NOLINE);
    world();
    add(3, 0, 0x0C0320, 1, 8, 1);
    one("line 8", RDCU_IRQ_NOLINE);
    world();
    add(3, 0, 0x0C0320, 1, 13, 1);
    one("line 13", RDCU_IRQ_NOLINE);
    world();
    elcr = 0xFFFF;                      /* no such registers: the bus floats */
    add(3, 0, 0x0C0320, 1, 10, 1);
    one("edge/level registers reading all ones", RDCU_IRQ_NOELCR);
    world();
    elcr = 0x0800;
    add(3, 0, 0x0C0320, 1, 10, 1);
    one("an edge-triggered line", RDCU_IRQ_EDGE);
    world();
    f = add(3, 0, 0x0C0330, 1, 11, 1);
    f->cfg[6] = 0x10;
    f->cfg[0x34] = 0x40;
    f->cfg[0x40] = 0x01;                /* power management, then MSI */
    f->cfg[0x41] = 0x50;
    f->cfg[0x50] = 0x05;
    f->cfg[0x52] = 0x01;
    one("MSI enabled", RDCU_IRQ_MSI);
    f->cfg[0x52] = 0x00;
    one("the same with MSI off", RDCU_IRQ_USED);
    f->cfg[0x50] = 0x11;
    f->cfg[0x53] = 0x80;
    one("MSI-X enabled", RDCU_IRQ_MSI);
    world();
    add(3, 0, 0x0C0320, 4, 10, 1);
    add(6, 0, 0x020000, 1, 10, 1);      /* a network card on the same line */
    one("a foreign function on a masked level line", RDCU_IRQ_SHMASKED);
    check(strcmp(rdcu_irq_why(RDCU_IRQ_SHMASKED),
                 "the shared line was masked as found: the other function has no handler") == 0,
          "the reason text for a shared line masked as found");
    imr &= ~(1u << 10);
    one("an open shared line", RDCU_IRQ_USED);
    fns[1].cfg[5] |= 4;
    one("INTx disabled at loading", RDCU_IRQ_DISABLED);
    fns[1].cfg[5] &= (u8)~4;
    fns[1].keeps = 0;
    one("INTx disable does not stick", RDCU_IRQ_SHARED);
    check(t.hc[0].sharer == ((6 << 3) | 0), "the sharer named");
    world();
    add(3, 0, 0x0C0320, 4, 10, 1);
    add(6, 0, 0x020000, 0, 10, 1);      /* the same value in 3Ch and no pin: not a sharer */
    one("a function without a pin naming the line", RDCU_IRQ_USED);
    world();
    elcr = 0xCC00;
    add(3, 0, 0x0C0320, 4, 14, 1);
    one("line 14", RDCU_IRQ_IDE);
    world();
    imr = 0x8AB8;                       /* line 10 unmasked as found */
    add(3, 0, 0x0C0320, 4, 10, 1);
    one("a line unmasked as found", RDCU_IRQ_INUSE);
    world();
    vec[0x72] = 0;
    add(3, 0, 0x0C0320, 4, 10, 1);
    one("a null vector", RDCU_IRQ_NOVECTOR);
    world();
    add(3, 0, 0x0C0320, 4, 5, 1);
    elcr = 0x0C20;
    one("a line of the first PIC", RDCU_IRQ_USED);
    check(t.hc[0].vector == 0xF000FF53UL, "its vector read at 0Dh");

    /* the switch */
    world();
    add(3, 0, 0x0C0320, 4, 10, 1);
    scan(1, 0);
    check(t.nhc == 1 && t.hc[0].why == RDCU_IRQ_SWITCH && !t.all, "the switch for polling only");

    /* two controllers of this driver on one line are not sharers of each other */
    world();
    add(3, 0, 0x0C0320, 4, 11, 1);
    add(5, 0, 0x0C0300, 4, 11, 0);
    scan(0, 0);
    check(t.nhc == 2 && t.hc[0].why == RDCU_IRQ_USED && t.hc[1].why == RDCU_IRQ_USED && t.all &&
          t.hc[0].ours == 1 && t.hc[1].ours == 1, "two of this driver's controllers on one line");

    /* a type left alone is a foreign function to the others */
    imr &= ~(1u << 11);
    scan(0, 1);
    check(t.nhc == 1 && t.hc[0].type == 0x20 && t.hc[0].why == RDCU_IRQ_USED && t.hc[0].sharer == (5u << 3),
          "a controller type left alone counts as foreign");

    /* one controller refused: no mode for all */
    world();
    add(3, 0, 0x0C0320, 4, 10, 1);
    add(4, 0, 0x0C0330, 1, 11, 0);
    add(7, 0, 0x010100, 1, 11, 1);
    scan(0, 0);
    check(t.nhc == 2 && t.hc[0].why == RDCU_IRQ_USED && t.hc[1].why == RDCU_IRQ_SHARED && !t.all,
          "one controller on a shared line cannot disable INTx");

    /* a multi-function device, and a device whose header says one function */
    world();
    f = add(0x1D, 0, 0x0C0300, 1, 10, 1);
    f->cfg[0x0E] = 0x80;
    add(0x1D, 1, 0x0C0300, 2, 11, 1);
    add(0x1D, 7, 0x0C0320, 4, 10, 1);
    add(0x1E, 0, 0x0C0310, 1, 11, 1);
    add(0x1E, 3, 0x0C0310, 1, 5, 1);    /* behind a single-function header: not there */
    scan(0, 0);
    check(t.nhc == 4, "the functions of a multi-function device read, those behind a single-function header not");

    /* no controller at all: no mode */
    world();
    scan(0, 0);
    check(t.nhc == 0 && !t.all, "no controller");

    /* more controllers than the table holds */
    world();
    for (i = 1; i <= 10; i++) add(i, 0, 0x0C0300, 1, 10, 1);
    scan(0, 0);
    check(t.nhc == RDCU_IRQ_MAXHC && t.more == 2 && !t.all, "controllers beyond the table counted, and no mode for all");

    /* an access of CFCh by the interrupted program after the scan reads its own function */
    world();
    add(3, 0, 0x0C0320, 4, 10, 1);
    cf8 = 0x80000000UL | (3UL << 11) | 0x3C;
    scan(0, 0);
    check((m_in32(0xCFC) & 0xFFFF) == 0x040A, "the interrupted program's own access after the scan");

    /* the switches that leave a type to the BIOS (record 0002, section 4.27):
       their bits as RdcUsbDisableControllers' and the scan passing over each */
    check(rdcu_hc_leave(0) == 0 && rdcu_hc_leave(0x0010 | 0x0100 | 0x00010000UL | 0x00400000UL) == 0,
          "no type switch: nothing left, whatever else is set (/V, /NOMSC, /S, WINUSB's /NOROUTE bit)");
    check(rdcu_hc_leave(OPT_NOUHCI) == 1 && rdcu_hc_leave(OPT_NOOHCI) == 2 && rdcu_hc_leave(OPT_NOEHCI) == 4 &&
          rdcu_hc_leave(OPT_NOXHCI) == 8, "each switch its own bit: UHCI 0, OHCI 1, EHCI 2, xHCI 3");
    check(rdcu_hc_leave(OPT_NOUHCI | OPT_NOOHCI | OPT_NOEHCI | OPT_NOXHCI) == 15 &&
          rdcu_hc_leave(OPT_NOEHCI | OPT_NOUHCI | 0x0080) == 5, "switches together");
    check(rdcu_hc_left(4, 0x20) && !rdcu_hc_left(4, 0x00) && !rdcu_hc_left(4, 0x10) && !rdcu_hc_left(4, 0x30) &&
          !rdcu_hc_left(15, 0x40) && !rdcu_hc_left(15, 0x21) && !rdcu_hc_left(15, 0xFE),
          "a type left only by its own bit; no other programming interface is a type");
    check(strcmp(rdcu_hc_switch(0x00), "/NOUHCI") == 0 && strcmp(rdcu_hc_switch(0x10), "/NOOHCI") == 0 &&
          strcmp(rdcu_hc_switch(0x20), "/NOEHCI") == 0 && strcmp(rdcu_hc_switch(0x30), "/NOXHCI") == 0,
          "each type's switch named");
    for (i = 0; i < 16; i++) {
        static const u32 types[4] = { 0x0C0300, 0x0C0310, 0x0C0320, 0x0C0330 };
        u32 k, n = 0, ok = 1, before[4];
        char line[120];
        world();
        for (k = 0; k < 4; k++) add(3 + k, 0, types[k], 1, 10, 1);
        for (k = 0; k < 4; k++) before[k] = fns[1 + k].cfg[4] | ((u32)fns[1 + k].cfg[5] << 8);
        scan(0, i);
        for (k = 0; k < 4; k++) {
            u32 j, listed = 0;
            for (j = 0; j < t.nhc; j++)
                if (t.hc[j].dev == 3 + k) listed = 1;
            if (listed == ((i >> k) & 1)) ok = 0;
            if (!listed) n++;
            if ((fns[1 + k].cfg[4] | ((u32)fns[1 + k].cfg[5] << 8)) != before[k]) ok = 0;
        }
        sprintf(line, "leave %lu: the four types, each listed unless left, %lu passed over", i, n);
        check(ok && t.nhc == 4 - n, line);
    }

    /* the stub's decisions */
    check(!rdcu_irq_owned(0x0107, 0x0000), "no interrupt status: not ours");
    check(rdcu_irq_owned(0x0107, 0x0008), "interrupt status with INTx enabled: ours");
    check(!rdcu_irq_owned(0x0507, 0x0008), "interrupt status with INTx disabled: quieted, not asserting, not ours");
    check(!rdcu_irq_owned(0x0507, 0x0000), "INTx disabled and no status: not ours");
    check(rdcu_irq_spurious(7, 0x00, 0x00) == 1, "line 7 with its in-service bit clear: spurious, no end of interrupt");
    check(rdcu_irq_spurious(7, 0x80, 0x00) == 0, "line 7 in service: real");
    check(rdcu_irq_spurious(15, 0x04, 0x00) == 2,
          "line 15 with its in-service bit clear: spurious, the cascade's end of interrupt only");
    check(rdcu_irq_spurious(15, 0x04, 0x80) == 0, "line 15 in service: real");
    check(rdcu_irq_spurious(10, 0x00, 0x00) == 0 && rdcu_irq_spurious(11, 0x04, 0x08) == 0,
          "other lines are never spurious by this test");

    stage4();
    shared_lines();
    failed_gate();
    hold_recovery();

    printf("  irqmodel: %lu checks, %lu failures\n", checks, failures);
    return failures ? 1 : 0;
}
