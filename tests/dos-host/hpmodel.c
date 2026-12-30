/* hpmodel.c - src/dos/rdcuhp.c, PCI Express hot plug done by the driver on
   DOS (design record 0034, sections 3.2, 4.4, 5 and 11.4, lane D4;
   questions 937 to 944), with the services of rdcutsv.c and the contexts of
   rdcuctx.c, over rdc-usb-core's hot plug (src/usb4/rdcupcihp.c,
   tbt_pcihp.c, tbt_brnum.c, tbt_topo.c) and its modelled configuration
   space (tests/host/test_pcihp.c, taken for its model alone, as its
   test_pcihp_ct.c takes it): a watched Root Port with a slot, its power
   controller and attention button, the functions that arrive behind it.

   Written new in rdc-usb-dos; test code, not a driver of this project. Built
   for the build host with rdc-usb-core's src/include, src/usb4,
   tests/xhci98 and tests/host on the include path and not src/dos, linked
   with rdcuswt.asm assembled for the build host. The test stands for
   rdcuplt.h (the model's configuration space by mechanism #1's lengths, its
   clock in milliseconds), for rdcutb.c's rdcu_tb_host_loc, and for the
   seam's side in rdcuusb.c (rdcu_hp_add, rdcu_hp_stop, rdcu_hp_gone, the
   answers and the drop), which it records and answers as each case asks;
   the timer entry calls rdcu_hp_turn once a millisecond. A failed check
   prints FAILED and the run exits 1. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../src/dos/rdcutsv.h"

#define TEST_PCIHP_MODEL_ONLY
#include "test_pcihp.c"
#undef CHECK
#undef CHECK_EQ
#define CLS_OHCI  0x0C0310UL             /* the model names no OHCI of its own */

#if !defined(__WATCOMC__) && !defined(__cdecl)
#define __cdecl
#endif

static int fails, nchecks;
static const char *cas = "";
#define CHECK(c, what) do { nchecks++; if (!(c)) { fails++; printf("FAILED %s: %s (line %d)\n", cas, what, __LINE__); } } while (0)

void __cdecl rdcu_work_body(void);
void __cdecl rdcu_work_body(void)
{
    printf("FAILED: the seam worker's body entered\n");
    exit(1);
}

/* ---- rdcuplt.h over the model ---- */

static long heap_live;
static unsigned long stall_us, deferred_runs, dma_calls, map_calls, bad_len;
static char lines[4096][160];
static unsigned nlines, mark;
static int verbose;                     /* hpmodel -v: every line logged printed */

void *rdcu_plt_alloc(unsigned long size)
{
    void *p = calloc(1, size + 16);
    if (p) heap_live++;
    return p;
}
void rdcu_plt_free(void *p)
{
    if (p) heap_live--;
    free(p);
}
void *rdcu_plt_dma_alloc(unsigned long size, unsigned long align, unsigned long *phys)
{
    (void)size; (void)align;
    dma_calls++;
    *phys = 0;
    return 0;
}
void rdcu_plt_dma_free(void *p, unsigned long size) { (void)p; (void)size; dma_calls++; }
void rdcu_plt_dma_keep(void) { dma_calls++; }
unsigned long rdcu_plt_ms(void) { return m.Now; }
unsigned long rdcu_plt_ticks(void) { return m.Now * 1000UL; }
unsigned long rdcu_plt_khz(void) { return 1000UL; }
void rdcu_plt_stall(unsigned long us)
{
    stall_us += us;
    m.Now += stall_us / 1000UL;
    stall_us %= 1000UL;
}
static unsigned long slow_log;       /* ms a line logged takes */
int rdcu_plt_log(const char *line)
{
    m.Now += slow_log;
    if (verbose) printf("  %lu ms: %s\n", (unsigned long)m.Now, line);
    if (nlines < 4096) {
        strncpy(lines[nlines], line, sizeof(lines[0]) - 1);
        lines[nlines][sizeof(lines[0]) - 1] = 0;
        nlines++;
    }
    return 1;
}
/* mechanism #1's lengths over the model's dwords */
unsigned long rdcu_plt_cfg_read(unsigned long loc, unsigned long off, unsigned long len)
{
    ULONG v = 0xFFFFFFFFUL;
    if ((len != 1 && len != 2 && len != 4) || (off & (len - 1)) != 0 || off >= 256) {
        bad_len++;
        return 0xFFFFFFFFUL;
    }
    if (!mread(NULL, loc, off & ~3UL, &v)) v = 0xFFFFFFFFUL;
    v >>= 8 * (off & 3UL);
    return len == 4 ? v : len == 2 ? (v & 0xFFFFUL) : (v & 0xFFUL);
}
void rdcu_plt_cfg_write(unsigned long loc, unsigned long off, unsigned long len, unsigned long val)
{
    if ((len != 1 && len != 2 && len != 4) || (off & (len - 1)) != 0 || off >= 256) {
        bad_len++;
        return;
    }
    (void)mwrite(NULL, loc, off, len, val);
}
unsigned long rdcu_plt_pci_last(void) { return 255; }
void rdcu_plt_pci_raise(unsigned long bus) { (void)bus; }
volatile void *rdcu_plt_map(unsigned long phys, unsigned long len)
{
    (void)phys; (void)len;
    map_calls++;
    return 0;
}
unsigned long rdcu_plt_rd32(volatile void *base, unsigned long off) { (void)base; (void)off; return 0xFFFFFFFFUL; }
void rdcu_plt_wr32(volatile void *base, unsigned long off, unsigned long val) { (void)base; (void)off; (void)val; }
void rdcu_plt_deferred(void) { deferred_runs++; }
int rdcu_plt_budget_spent(void) { return 0; }
void rdcu_plt_budget_start(void) {}

/* ---- rdcutb.c's side ---- */

static unsigned long host_loc = 0xFFFFFFFFUL;
unsigned long rdcu_tb_host_loc(unsigned i) { return i == 0 ? host_loc : 0xFFFFFFFFUL; }

/* ---- the seam's side (rdcuusb.c) ---- */

#define SEAM_MAX 16
static unsigned long adds, add_loc[SEAM_MAX], add_cls[SEAM_MAX];
static unsigned long stops, stop_loc[SEAM_MAX], stop_gen[SEAM_MAX];
static unsigned long gones, gone_loc[SEAM_MAX];
static unsigned long dropped_marks, dropped_bdf[SEAM_MAX];   /* rdcu_stopped_gone: the controllers told gone */
static unsigned long ans_loc[SEAM_MAX], ans_gen[SEAM_MAX], ans_why[SEAM_MAX], nans, ans_read;
static unsigned long unstops, unstop_taken;
static unsigned long regens, regen_loc[64], regen_old[64], regen_new[64];
static unsigned long drops, dropped, seam_full;
static unsigned long refuse_cls, refuse_gone;        /* the seam refuses an addition of this class: its queue full for it */
static char order[64];                  /* the seam's calls taken, in order: A(dd), S(top), G(one) */
static unsigned norder;
static void took(char c)
{
    if (norder < sizeof(order) - 1) order[norder++] = c;
    order[norder] = 0;
}

int rdcu_hp_add(unsigned long loc, unsigned long gen, unsigned long id, unsigned long cls)
{
    (void)id;
    (void)gen;
    if (seam_full || (refuse_cls != 0 && cls == refuse_cls)) return 0;
    took('A');
    if (adds < SEAM_MAX) {
        add_loc[adds] = loc;
        add_cls[adds] = cls;
    }
    adds++;
    return 1;
}
int rdcu_hp_stop(unsigned long loc, unsigned long gen)
{
    if (seam_full) return 0;
    took('S');
    if (stops < SEAM_MAX) {
        stop_loc[stops] = loc;
        stop_gen[stops] = gen;
    }
    stops++;
    return 1;
}
void rdcu_stopped_gone(RDCU_U32 bdf)
{
    if (dropped_marks < SEAM_MAX) dropped_bdf[dropped_marks] = bdf;
    dropped_marks++;
}
/* how often a controller's stopped places were dropped */
static unsigned long drops_of(unsigned long bdf)
{
    unsigned long i, n = 0;
    for (i = 0; i < dropped_marks && i < SEAM_MAX; i++)
        if (dropped_bdf[i] == bdf) n++;
    return n;
}
int rdcu_hp_gone(unsigned long loc, unsigned long gen)
{
    (void)gen;
    if (seam_full || refuse_gone) return 0;
    took('G');
    if (gones < SEAM_MAX) gone_loc[gones] = loc;
    gones++;
    return 1;
}
void rdcu_hp_regen(unsigned long loc, unsigned long gen, unsigned long now)
{
    if (regens < 64) {
        regen_loc[regens] = loc;
        regen_old[regens] = gen;
        regen_new[regens] = now;
    }
    regens++;
}
int rdcu_hp_unstop(unsigned long loc, unsigned long gen)
{
    (void)loc;
    (void)gen;
    unstops++;
    return (int)unstop_taken;
}
int rdcu_hp_answer(unsigned long *loc, unsigned long *gen, unsigned long *why)
{
    if (ans_read >= nans) return 0;
    *loc = ans_loc[ans_read];
    *gen = ans_gen[ans_read];
    *why = ans_why[ans_read];
    ans_read++;
    return 1;
}
void rdcu_hp_drop(void) { drops++; }
int rdcu_hp_dropped(void) { return (int)dropped; }

/* the seam's answer to stop k, as its worker gives it after the controller's removal */
static void answer_why(unsigned long k, unsigned long why)
{
    if (nans < SEAM_MAX && k < SEAM_MAX) {
        ans_loc[nans] = stop_loc[k];
        ans_gen[nans] = stop_gen[k];
        ans_why[nans] = why;
        nans++;
    }
}
static void answer(unsigned long k) { answer_why(k, 0); }

/* ---- driving ---- */

static void tick(void)
{
    m.Now++;
    rdcu_hp_turn();
}

static void run_ms(unsigned long ms)
{
    while (ms--) tick();
}

static int said(const char *s)
{
    unsigned i;
    for (i = mark; i < nlines; i++)
        if (strstr(lines[i], s) != NULL) return 1;
    return 0;
}

static int fig(struct rdcu_hp_fig *f)
{
    memset(f, 0, sizeof(*f));
    return rdcu_hp_figures(f);
}

static void reset_seam(void)
{
    adds = stops = gones = dropped_marks = nans = ans_read = drops = dropped = seam_full = refuse_cls = refuse_gone = unstops = regens = unstop_taken = 0;
    norder = 0;
    order[0] = 0;
    host_loc = 0xFFFFFFFFUL;
    mark = nlines;
    if (verbose) printf("case: %s\n", cas);
}

/* a watched Root Port at 00:01.0 with a power controller and its button; behind
   it an xHCI (with a second function, a UHCI) and an NVMe function, the card in */
static ULONG px, pu, pz;
static unsigned long xloc = 0x0100UL;               /* 01:00.0, where the xHCI is placed */
static unsigned long granted[1] = { 0x0008UL };     /* 00:01.0 */
static ULONG card(void)
{
    ULONG port;
    mreset();
    port = mport(1, 1);
    px = madd(port, 0, 0, 0x15B51022UL, CLS_XHCI, 0);
    m.N[px].Header |= 0x800000UL;
    mbar(px, 0, 0x10000UL, 0x4UL);
    pu = madd(port, 0, 1, 0x24C28086UL, CLS_UHCI, 0);
    mbar(pu, 4, 0x20UL, 1UL);
    pz = madd(port, 1, 0, 0xA8041234UL, CLS_NVME, 0);
    mbar(pz, 0, 0x4000UL, 0);
    m.N[port].CardIn = 1;
    m.Now = 1000;
    return port;
}

/* the handle at its end: stopped, dropped, destroyed; nothing of it left */
static void finish(void)
{
    struct rdcu_hp_fig f;
    unsigned long t;
    rdcu_hp_down(RDCU_TB_STOP);
    dropped = 1;
    for (t = 0; t < 100 && !rdcu_hp_down_done(); t++) tick();
    CHECK(fig(&f) && f.state == 4 && heap_live == 0, "the case's handle destroyed, nothing left");
}

/* ---- the cases ---- */

static void c_none(void)
{
    struct rdcu_hp_fig f;
    cas = "no port granted";
    reset_seam();
    rdcu_hp_ports(granted, 0);
    rdcu_hp_boot();
    run_ms(100);
    CHECK(!fig(&f) && f.state == 0 && f.calls == 0, "no handle, never called");
    CHECK(heap_live == 0, "nothing allocated");
    rdcu_hp_down(RDCU_TB_STOP);
    CHECK(rdcu_hp_down_done() && drops == 0, "a stop has nothing to wait for");
    rdcu_hp_up();
    run_ms(10);
    CHECK(!fig(&f) && f.makes == 0, "not made at the start after it");
    CHECK(!rdcu_hp_settling() && !rdcu_hp_shutdown(), "no boot wait and nothing at the unload");
    rdcu_hp_act(0, RDCU_TBT_ACT_UP, 0, 1, 0, 0);
    CHECK(said("an action not given"), "an action with no hot plug logged");
}

static void c_refused(void)
{
    struct rdcu_hp_fig f;
    unsigned long bad[1] = { 0x0010UL };            /* 00:02.0: no function */
    cas = "a port that is not one";
    reset_seam();
    card();
    rdcu_hp_ports(bad, 1);
    CHECK(said("1 port(s) granted to the hot plug: 00:02.0"), "the grant logged");
    rdcu_hp_boot();
    run_ms(50);
    CHECK(fig(&f) && f.state == 4 && f.calls == 0, "not made");
    CHECK(said("its state not made: no hot plug"), "logged");
    CHECK(heap_live == 0, "its context given back");
    CHECK(m.Writes == 0, "nothing written");
}

static void c_arrival(void)
{
    struct rdcu_hp_fig f;
    ULONG port;
    cas = "an arrival";
    reset_seam();
    port = card();
    rdcu_hp_ports(granted, 1);
    rdcu_hp_boot();
    CHECK(fig(&f) && f.state == 1 && f.makes == 1, "made at the boot");
    CHECK(rdcu_hp_settling(), "the boot wait goes on while the handle is new");
    run_ms(6000);
    CHECK(fig(&f) && f.placed == 3, "three functions placed");
    CHECK(adds == 1 && add_loc[0] == xloc && bdfOf(px) == xloc && add_cls[0] == CLS_XHCI,
          "the xHCI given to the seam to start");
    CHECK(f.started == 1 && f.told == 3, "one started, three told");
    CHECK(said("placed, not a controller this host starts: left"), "the UHCI and the NVMe function logged and left");
    CHECK(placedIn(px, WIN_LO, WIN_HI) && apart(px, pz), "the xHCI's BARs placed in the port's window");
    CHECK((m.N[px].Cmd & 7UL) == 0, "the xHCI left not decoding for the seam's start");
    CHECK(!rdcu_hp_settling(), "the boot wait ends once quiet");
    CHECK(bad_len == 0 && dma_calls == 0 && map_calls == 0, "every access of mechanism #1's lengths, no DMA, no map");
    CHECK(m.N[port].SlotCtl & 0x0400UL ? 0 : 1, "the slot powered");
    finish();
    CHECK((m.N[port].SlotCtl & 0x0400UL) == 0, "the slot left powered at the destruction");
}

static void c_kicks(void)
{
    struct rdcu_hp_fig f;
    unsigned long k0;
    ULONG q;
    unsigned long two[2] = { 0x0008UL, 0x0510UL };  /* 00:01.0, and 05:02.0 with its slot empty */
    cas = "the actions as kicks";
    reset_seam();
    card();
    q = madd(ROOT, 2, 0, 0x12358086UL, CLS_BRIDGE, 1);
    m.N[q].FixedBus = 5;
    m.N[q].Buses = 0x00100905UL;
    m.N[q].Pcie = 1;
    m.N[q].PType = 4;
    m.N[q].LinkRep = 1;
    m.N[q].SlotCap = 0x00000060UL;
    rdcu_hp_ports(two, 2);
    rdcu_hp_boot();
    run_ms(6000);
    CHECK(fig(&f) && f.state == 1 && f.ports == 2, "two ports watched");
    k0 = f.kicks;
    host_loc = 0x0000UL;                            /* the host interface on bus 0 */
    rdcu_hp_act(0, RDCU_TBT_ACT_UP, 0, 1, 1, 0x0510UL);
    fig(&f);
    CHECK(f.kicks == k0 + 1, "the port the action names kicked, that one alone");
    rdcu_hp_act(0, RDCU_TBT_ACT_DOWN, 0, 1, 1, 0x0900UL);
    fig(&f);
    CHECK(f.kicks == k0 + 2, "a bridge not granted: the port on the host interface's bus alone");
    rdcu_hp_act(0, RDCU_TBT_ACT_DOWN, 0, 1, 0, 0);
    fig(&f);
    CHECK(f.kicks == k0 + 3, "no bridge named: the port on the host interface's bus alone");
    host_loc = 0x0700UL;
    rdcu_hp_act(0, RDCU_TBT_ACT_RESYNC, 1, 0, 0, 0);
    fig(&f);
    CHECK(f.kicks == k0 + 5, "no port on its bus: every granted port");
    host_loc = 0xFFFFFFFFUL;
    rdcu_hp_act(3, RDCU_TBT_ACT_DEEP, 0, 0, 0, 0);
    fig(&f);
    CHECK(f.kicks == k0 + 7, "an unknown host interface: every granted port");
    run_ms(3000);
    CHECK(adds == 1 && fig(&f) && f.placed == 3, "a look again tells nothing again");
    finish();
}

static void c_button(void)
{
    struct rdcu_hp_fig f;
    ULONG port;
    unsigned long k;
    cas = "the attention button";
    reset_seam();
    port = card();
    rdcu_hp_ports(granted, 1);
    rdcu_hp_boot();
    run_ms(6000);
    m.N[port].SlotSta |= 0x1UL;                     /* the button pressed */
    run_ms(TBT_PCIHP_WINDOW_MS + 2000);
    CHECK(stops == 1 && stop_loc[0] == xloc, "the xHCI's stop given to the seam");
    fig(&f);
    CHECK(f.stops == 1 && f.answers == 0, "its stop alone asked, not yet answered");
    CHECK((m.N[port].SlotCtl & 0x0400UL) == 0, "the slot powered until the seam answers");
    k = gones;
    answer(0);
    run_ms(3000);
    fig(&f);
    CHECK(f.answers == 1, "the seam's answer given");
    CHECK((m.N[port].SlotCtl & 0x0400UL) != 0, "the slot powered off");
    CHECK(f.gones == 3 && gones == k + 1 && gone_loc[k] == xloc, "gone: the seam told of its xHCI alone");
    CHECK(dropped_marks == 3 && drops_of(xloc) == 1 && dropped_bdf[0] != dropped_bdf[1] &&
          dropped_bdf[1] != dropped_bdf[2] && dropped_bdf[0] != dropped_bdf[2],
          "gone after the button's stop: each function's stopped places dropped");
    CHECK(f.told == 0, "nothing told kept");
    finish();
}

static void c_removal(void)
{
    struct rdcu_hp_fig f;
    ULONG port;
    cas = "a surprise removal";
    reset_seam();
    port = card();
    rdcu_hp_ports(granted, 1);
    rdcu_hp_boot();
    run_ms(6000);
    m.N[port].CardIn = 0;
    run_ms(3000);
    fig(&f);
    CHECK(f.gones == 3 && gones == 1 && gone_loc[0] == xloc, "gone: the seam told of its xHCI");
    CHECK(stops == 0, "no stop asked");
    m.N[port].CardIn = 1;
    m.N[port].CardAt = m.Now;
    run_ms(6000);
    CHECK(adds == 2 && add_loc[1] == xloc, "put back: given to the seam again");
    finish();
}

static void c_full(void)
{
    struct rdcu_hp_fig f;
    ULONG port;
    cas = "the seam's queue full";
    reset_seam();
    port = card();
    seam_full = 1;
    rdcu_hp_ports(granted, 1);
    rdcu_hp_boot();
    run_ms(6000);
    CHECK(adds == 0 && fig(&f) && f.full != 0, "not given, counted");
    seam_full = 0;
    run_ms(2);
    CHECK(adds == 1 && add_loc[0] == xloc && fig(&f) && f.started == 1, "given again at the next turn");
    seam_full = 1;
    m.N[port].SlotSta |= 0x1UL;
    run_ms(TBT_PCIHP_WINDOW_MS + 2000);
    fig(&f);
    CHECK(stops == 0 && f.stops == 1 && f.answers == 0, "its stop refused by the queue: not answered");
    CHECK((m.N[port].SlotCtl & 0x0400UL) == 0, "the slot powered meanwhile");
    seam_full = 0;
    run_ms(2);
    CHECK(stops == 1 && stop_loc[0] == xloc, "its stop given again");
    seam_full = 1;
    answer(0);
    run_ms(3000);
    fig(&f);
    CHECK(f.answers == 1 && (m.N[port].SlotCtl & 0x0400UL) != 0, "answered, the slot powered off");
    CHECK(f.gones == 3 && gones == 0 && f.told == 1, "its removal refused by the queue: the entry kept");
    CHECK(dropped_marks == 3 && drops_of(xloc) == 1, "the stopped places dropped though the seam has no removal yet");
    seam_full = 0;
    run_ms(2);
    CHECK(gones == 1 && gone_loc[0] == xloc && fig(&f) && f.told == 0, "its removal given again, the entry freed");
    finish();
}

static void c_owed_stop(void)
{
    struct rdcu_hp_fig f;
    ULONG port;
    cas = "a stop of a function whose start the queue refused";
    reset_seam();
    port = card();
    seam_full = 1;
    rdcu_hp_ports(granted, 1);
    rdcu_hp_boot();
    run_ms(6000);
    m.N[port].SlotSta |= 0x1UL;
    run_ms(TBT_PCIHP_WINDOW_MS + 2000);
    fig(&f);
    CHECK(adds == 0 && stops == 0 && f.answers == 1, "never started: answered at once, its start not given");
    run_ms(3000);
    CHECK((m.N[port].SlotCtl & 0x0400UL) != 0 && fig(&f) && f.told == 0, "the slot powered off, nothing kept");
    seam_full = 0;
    run_ms(2);
    CHECK(adds == 0, "the start owed given up");
    finish();
}

static void c_order(void)
{
    struct rdcu_hp_fig f;
    ULONG port;
    cas = "a removal before a new placement at the same place";
    reset_seam();
    port = card();
    rdcu_hp_ports(granted, 1);
    rdcu_hp_boot();
    run_ms(6000);
    CHECK(adds == 1 && strcmp(order, "A") == 0, "the xHCI given");
    seam_full = 1;
    m.N[port].CardIn = 0;
    run_ms(3000);
    m.N[port].CardIn = 1;
    m.N[port].CardAt = m.Now;
    run_ms(6000);
    CHECK(fig(&f) && f.placed == 6 && gones == 0 && adds == 1, "gone and placed again with the queue full: neither given");
    seam_full = 0;
    refuse_gone = 1;
    run_ms(2);
    CHECK(adds == 1 && gones == 0, "the new start held while the removal is owed");
    refuse_gone = 0;
    run_ms(2);
    CHECK(strcmp(order, "AGA") == 0 && add_loc[1] == xloc && gone_loc[0] == xloc, "the removal given before the new start");
    finish();
}

static void c_ehci(void)
{
    ULONG port, o, e;
    cas = "an EHCI and its companion";
    reset_seam();
    mreset();
    port = mport(1, 1);
    o = madd(port, 0, 0, 0x003F106BUL, CLS_OHCI, 0);
    m.N[o].Header |= 0x800000UL;
    mbar(o, 0, 0x1000UL, 0);
    e = madd(port, 0, 1, 0x0040106BUL, CLS_EHCI, 0);
    mbar(e, 0, 0x1000UL, 0);
    m.N[port].CardIn = 1;
    m.Now = 1000;
    refuse_cls = CLS_EHCI;
    rdcu_hp_ports(granted, 1);
    rdcu_hp_boot();
    run_ms(6000);
    CHECK(adds == 0, "the OHCI held while its EHCI is owed");
    refuse_cls = 0;
    run_ms(2);
    CHECK(adds == 2 && add_cls[0] == CLS_EHCI && add_cls[1] == CLS_OHCI, "the EHCI given first, then its companion");
    finish();
}

/* rdcuhp.c's table made small (rdcu_hp_told_cap 3): a removal owed keeps one
   entry, so the third function of the next card is kept unread; its OHCI is
   not started before the EHCI kept after it is read */
extern unsigned rdcu_hp_told_cap;
static void c_kept(void)
{
    struct rdcu_hp_fig f;
    ULONG port, x, o, z, e;
    cas = "an event kept for want of an entry";
    reset_seam();
    mreset();
    port = mport(1, 1);
    x = madd(port, 1, 0, 0x15B51022UL, CLS_XHCI, 0);
    mbar(x, 0, 0x10000UL, 0);
    o = madd(port, 0, 0, 0x003F106BUL, CLS_OHCI, 0);
    m.N[o].Header |= 0x800000UL;
    mbar(o, 0, 0x1000UL, 0);
    z = madd(port, 0, 1, 0xA8041234UL, CLS_NVME, 0);
    mbar(z, 0, 0x4000UL, 0);
    e = madd(port, 0, 2, 0x0040106BUL, CLS_EHCI, 0);
    mbar(e, 0, 0x1000UL, 0);
    m.N[o].AppearAt = m.N[z].AppearAt = m.N[e].AppearAt = NEVER;
    m.N[port].CardIn = 1;
    m.Now = 1000;
    rdcu_hp_told_cap = 3;
    rdcu_hp_ports(granted, 1);
    rdcu_hp_boot();
    run_ms(6000);
    CHECK(adds == 1 && add_cls[0] == CLS_XHCI, "the first card's xHCI given");
    seam_full = 1;
    m.N[port].CardIn = 0;
    run_ms(3000);
    m.N[x].GoneAt = m.Now;
    m.N[o].AppearAt = m.N[z].AppearAt = m.N[e].AppearAt = m.Now;
    m.N[port].CardIn = 1;
    m.N[port].CardAt = m.Now;
    run_ms(6000);
    CHECK(fig(&f) && f.lost != 0 && f.placed == 3, "the next card's third function kept unread");
    seam_full = 0;
    refuse_gone = 1;
    run_ms(5);
    CHECK(adds == 1 && gones == 0, "no start while an event is kept, the removal refused");
    refuse_gone = 0;
    run_ms(5);
    CHECK(gones == 1 && adds == 3 && add_cls[1] == CLS_EHCI && add_cls[2] == CLS_OHCI,
          "the removal, then the EHCI read last started first, then its companion");
    rdcu_hp_told_cap = 64;
    finish();
}

/* ---- design record 0052: the NVMe side, a stub recording what rdcuhp.c gives it ---- */
static unsigned long nv_placed_n, nv_loc, nv_gen, nv_port, nv_stops, nv_stop_gen, nv_gones, nv_drops;
static int nv_dropped_v, nv_ans_owed, nv_ans_clean, nv_placed_ret = 1;
static unsigned st_survey(const unsigned long *locs, unsigned n, unsigned long *ports, unsigned np, int whole)
{
    (void)whole;
    (void)locs;
    (void)n;
    (void)ports;
    return np;
}
static int st_cm_off(unsigned long loc)
{
    (void)loc;
    return 0;
}
static int st_placed(unsigned long loc, unsigned long gen, unsigned long port, unsigned long id)
{
    (void)id;
    nv_placed_n++;
    nv_loc = loc;
    nv_gen = gen;
    nv_port = port;
    return nv_placed_ret;
}
static int st_stop(unsigned long loc, unsigned long gen)
{
    (void)loc;
    nv_stops++;
    nv_stop_gen = gen;
    return 1;
}
static int st_gone(unsigned long loc, unsigned long gen)
{
    (void)loc;
    (void)gen;
    nv_gones++;
    return 1;
}
static int st_answer(unsigned long *loc, unsigned long *gen, int *clean)
{
    if (!nv_ans_owed) return 0;
    nv_ans_owed = 0;
    *loc = nv_loc;
    *gen = nv_stop_gen;
    *clean = nv_ans_clean;
    return 1;
}
static void st_drop(void) { nv_drops++; }
static int st_dropped(void) { return nv_dropped_v; }
static unsigned long nv_named_loc, nv_unnamed_loc;
static unsigned nv_named_host, nv_unnamed_host;
static void st_named(unsigned host, unsigned long loc)
{
    nv_named_host = host;
    nv_named_loc = loc;
}
static void st_unnamed(unsigned host, unsigned long loc)
{
    nv_unnamed_host = host;
    nv_unnamed_loc = loc;
}
/* rdcuhp.c's event source, given events first that the core's model never
   makes: a departure of an older generation, a stop of an NVMe function */
extern RDCU_BOOL (*rdcu_hp_event_src)(RDCU_PCIHP *hp, RDCU_PCIHP_EVENT *event);
static RDCU_PCIHP_EVENT inj[4];
static unsigned ninj;
static RDCU_BOOL inj_src(RDCU_PCIHP *hp, RDCU_PCIHP_EVENT *event)
{
    unsigned i;
    if (ninj != 0) {
        *event = inj[0];
        for (i = 1; i < ninj; i++) inj[i - 1] = inj[i];
        ninj--;
        return RDCU_TRUE;
    }
    return RdcuPciHpEvent(hp, event);
}
static void inject(unsigned long kind, unsigned long loc, unsigned long gen)
{
    RDCU_PCIHP_EVENT *e = &inj[ninj++];
    memset(e, 0, sizeof(*e));
    e->Kind = kind;
    e->Location = loc;
    e->Port = granted[0];
    e->Generation = gen;
    e->Class = CLS_NVME;
}

static void c_suspend(void)
{
    struct rdcu_hp_fig f;
    unsigned long calls, k0, t;
    ULONG port;
    int over = 0;
    cas = "a suspend and a resume";
    reset_seam();
    port = card();
    rdcu_hp_ports(granted, 1);
    rdcu_hp_boot();
    run_ms(6000);
    rdcu_hp_down(RDCU_TB_SUSPEND);
    CHECK(rdcu_hp_down_done(), "suspended at once: no call parked");
    fig(&f);
    calls = f.calls;
    k0 = f.kicks;
    CHECK(f.state == 2, "suspended");
    m.N[port].CardIn = 0;
    run_ms(3000);
    fig(&f);
    CHECK(f.calls == calls && gones == 0, "not called while suspended");
    rdcu_hp_down(RDCU_TB_SUSPEND);
    CHECK(rdcu_hp_down_done(), "a second suspend changes nothing");
    CHECK(!rdcu_hp_rescanning(), "no look at the ports owed while suspended");
    rdcu_hp_up();
    CHECK(rdcu_hp_rescanning(), "the look at every port owed after the resume");
    fig(&f);
    calls = f.events;
    for (t = 0; t < 3000 && f.events == calls; t++) {
        tick();
        fig(&f);
    }
    CHECK(f.events != calls && rdcu_hp_rescanning(), "a look that gave an event: another call owed, the looks not told made");
    run_ms(6000);
    CHECK(!rdcu_hp_rescanning(), "made");
    k0 = f.kicks - 1;
    rdcu_hp_act(0, RDCU_TBT_ACT_UP, 0, 0, 1, granted[0]);
    CHECK(rdcu_hp_rescanning(), "a manager's kick after them: its look owed");
    run_ms(1000);
    CHECK(rdcu_hp_rescanning(), "not told made while a link may still settle");
    run_ms(2500);
    CHECK(!rdcu_hp_rescanning(), "made too");
    rdcu_hp_act(0, RDCU_TBT_ACT_UP, 0, 0, 1, granted[0]);
    for (t = 0; t < 1150; t++) tick();
    rdcu_hp_event_src = inj_src;
    fig(&f);
    calls = f.events;
    ninj = 0;
    for (; t < 4000 && rdcu_hp_rescanning() && f.events == calls; t++) {
        if (ninj == 0) inject(RDCU_PCIHP_EV_GONE, 0x7F00UL, 1);
        tick();
        fig(&f);
    }
    CHECK(f.events != calls && rdcu_hp_rescanning(), "an event at a look past the settling: another look owed");
    rdcu_hp_event_src = RdcuPciHpEvent;
    run_ms(6000);
    CHECK(!rdcu_hp_rescanning(), "made in the end");
    rdcu_hp_act(0, RDCU_TBT_ACT_UP, 0, 0, 1, granted[0]);
    k0++;
    rdcu_hp_event_src = inj_src;
    for (t = 0; t < 7000; t++) {
        if (ninj == 0) inject(RDCU_PCIHP_EV_GONE, 0x7F00UL, 1);
        tick();
    }
    ninj = 0;
    rdcu_hp_event_src = RdcuPciHpEvent;
    CHECK(!rdcu_hp_rescanning(), "at five seconds, whatever another port gives");
    run_ms(6000);
    for (t = 0; t < 7000; t++) {
        if (t % 1000 == 0) {
            rdcu_hp_act(0, RDCU_TBT_ACT_UP, 0, 0, 1, granted[0]);
            k0++;
        }
        tick();
        if (t < 4900) over |= !rdcu_hp_rescanning() << 1;
        else over |= !rdcu_hp_rescanning();
    }
    CHECK(over == 1, "nor the kicks of a port that keeps coming back: over once, not before");
    over = 0;
    run_ms(6000);
    rdcu_hp_act(0, RDCU_TBT_ACT_UP, 0, 0, 1, granted[0]);
    for (t = 0; t < 4950; t++) {
        if (t % 1000 == 900) rdcu_hp_act(0, RDCU_TBT_ACT_UP, 0, 0, 1, granted[0]);
        tick();
    }
    run_ms(300);
    CHECK(rdcu_hp_rescanning(), "a kick just before the five seconds end: its link given its time");
    for (t = 0; t < 1300; t++) {
        if (t % 1000 == 0) rdcu_hp_act(0, RDCU_TBT_ACT_UP, 0, 0, 1, granted[0]);
        tick();
        over |= !rdcu_hp_rescanning();
    }
    CHECK(over, "those after them not waited for");
    rdcu_hp_act(0, RDCU_TBT_ACT_UP, 0, 0, 1, granted[0]);
    CHECK(rdcu_hp_rescanning(), "a kick after a wait told over: a wait of its own");
    for (t = 0; t < 7000; t++) {        /* over, but not asked and so not told */
        if (t % 1000 == 0) rdcu_hp_act(0, RDCU_TBT_ACT_UP, 0, 0, 1, granted[0]);
        tick();
    }
    rdcu_hp_act(0, RDCU_TBT_ACT_UP, 0, 0, 1, granted[0]);
    CHECK(rdcu_hp_rescanning(), "a kick after it: a wait of its own too");
    run_ms(4000);
    rdcu_hp_act(0, RDCU_TBT_ACT_UP, 0, 0, 1, granted[0]);
    rdcu_hp_down(RDCU_TB_SUSPEND);
    run_ms(1500);
    CHECK(rdcu_hp_down_done(), "suspended with looks still owed");
    fig(&f);
    k0 = f.kicks;
    rdcu_hp_up();
    run_ms(500);
    CHECK(rdcu_hp_rescanning(), "a resume's looks given their own time");
    run_ms(6000);
    fig(&f);
    CHECK(f.state == 1 && f.kicks == k0 + 1, "resumed, every port looked at");
    CHECK(gones == 1 && gone_loc[0] == xloc, "what went meanwhile told gone");
    rdcu_hp_down(RDCU_TB_SUSPEND);
    rdcu_hp_up();
    fig(&f);
    CHECK(f.state == 1, "resumed at once");
    /* Windows' start with an offer (record 0034, section 4.5): kept, not stopped */
    rdcu_hp_down(RDCU_TB_HANDOVER);
    CHECK(rdcu_hp_down_done() && drops == 0, "nothing asked to be taken out");
    CHECK(fig(&f) && f.state == 2 && heap_live != 0, "only suspended");
    rdcu_hp_up();
    run_ms(100);
    CHECK(fig(&f) && f.state == 1 && f.makes == 1, "the same handle after Windows");
    finish();
}

static void c_stop(void)
{
    struct rdcu_hp_fig f;
    ULONG port;
    cas = "Windows' start and its end";
    reset_seam();
    port = card();
    rdcu_hp_ports(granted, 1);
    rdcu_hp_boot();
    run_ms(6000);
    rdcu_hp_down(RDCU_TB_STOP);
    CHECK(drops == 1 && !rdcu_hp_down_done(), "the seam asked to take out what it started; not ended");
    run_ms(200);
    CHECK(fig(&f) && f.state == 3 && heap_live != 0, "not destroyed before the seam has dropped");
    dropped = 1;
    run_ms(2);
    CHECK(rdcu_hp_down_done() && fig(&f) && f.state == 4 && heap_live == 0, "destroyed, its context given back");
    CHECK(said("handle destroyed, the slots left powered"), "logged");
    CHECK((m.N[port].SlotCtl & 0x0400UL) == 0, "the slot left powered");
    run_ms(500);
    CHECK(fig(&f) && f.makes == 1, "not made again before the start after it");
    dropped = 0;
    rdcu_hp_up();
    run_ms(6000);
    CHECK(fig(&f) && f.makes == 2 && f.state == 1, "made anew at the start after it");
    CHECK(adds == 2 && add_loc[1] == xloc, "the xHCI placed before told again and given to the seam");
    CHECK(placedIn(px, WIN_LO, WIN_HI), "its BARs kept");
    /* a restart: stopped, never made again */
    rdcu_hp_down(RDCU_TB_STOP);
    dropped = 1;
    run_ms(3000);
    CHECK(fig(&f) && f.state == 4 && f.makes == 2, "a restart's stop: destroyed, not made again");
    /* a stop after a suspend */
    rdcu_hp_up();
    run_ms(6000);
    rdcu_hp_down(RDCU_TB_SUSPEND);
    CHECK(fig(&f) && f.state == 2, "suspended");
    dropped = 0;
    rdcu_hp_down(RDCU_TB_STOP);
    CHECK(fig(&f) && f.state == 3 && !rdcu_hp_down_done(), "a stop after a suspend wins");
    dropped = 1;
    run_ms(5);
    CHECK(rdcu_hp_down_done() && heap_live == 0, "destroyed");
    CHECK(rdcu_hp_shutdown() == 0, "nothing at the unload");
}

static void press(ULONG port);
static int slot_is(ULONG port, unsigned long pic);
/* a press made while Windows had the computer is not carried out after it;
   one made after that is (design record 0059) */
static void c_press_stopped(void)
{
    ULONG port;
    cas = "a press while Windows runs";
    reset_seam();
    port = card();
    rdcu_hp_ports(granted, 1);
    rdcu_hp_boot();
    run_ms(6000);
    rdcu_hp_down(RDCU_TB_STOP);
    dropped = 1;
    run_ms(20);
    m.N[port].SlotSta |= 0x1UL;
    dropped = 0;
    rdcu_hp_up();
    run_ms(15000);
    CHECK(said("a press made while the hot plug was stopped: forgotten"), "logged");
    CHECK(stops == 0 && slot_is(port, 1) && (m.N[port].SlotCtl & 0x0400UL) == 0,
          "no stop asked: the slot stays powered");
    CHECK(adds == 2, "the xHCI given again");
    press(port);
    CHECK(stops == 1, "a press after that is served");
    answer(0);
    run_ms(3000);
    finish();
}

/* ... and at Windows' end, where the handle was made again at Windows' start
   and the image has not run since */
static void c_press_at_windows_end(void)
{
    ULONG port;
    cas = "a press unread at Windows' end";
    reset_seam();
    port = card();
    rdcu_hp_ports(granted, 1);
    rdcu_hp_boot();
    run_ms(6000);
    m.N[port].SlotSta |= 0x1UL;
    rdcu_hp_forget();                   /* the start asked at Windows' end */
    run_ms(15000);
    CHECK(stops == 0 && slot_is(port, 1) && (m.N[port].SlotCtl & 0x0400UL) == 0,
          "no stop asked: the slot stays powered");
    press(port);
    CHECK(stops == 1, "a press after that is served");
    answer(0);
    run_ms(3000);
    finish();
}

static const struct rdcu_nv_side nv_stub = { st_survey, st_cm_off, st_placed, st_stop, st_gone, st_answer, st_drop,
                                             st_dropped, st_named, st_unnamed };

/* the NVMe function alone behind the port */
static ULONG card_nvme(void)
{
    ULONG port;
    mreset();
    port = mport(1, 1);
    pz = madd(port, 0, 0, 0xA8041234UL, CLS_NVME, 0);
    mbar(pz, 0, 0x4000UL, 0);
    m.N[port].CardIn = 1;
    m.Now = 1000;
    return port;
}

static void c_nvme_mixed(void)
{
    cas = "an NVMe function beside a USB controller in one slot";
    reset_seam();
    nv_placed_n = 0;
    nv_dropped_v = 1;
    card();
    rdcu_nv_side = &nv_stub;
    rdcu_hp_ports(granted, 1);
    rdcu_hp_boot();
    run_ms(6000);
    CHECK(nv_placed_n == 0 && adds == 1, "the NVMe function not given: the core asks no stop of it");
    CHECK(said("left, its slot holds a USB controller"), "logged");
    finish();
    rdcu_nv_side = 0;
}

static void c_nvme(void)
{
    struct rdcu_hp_fig f;
    ULONG port;
    unsigned long a0;
    cas = "an NVMe function given to the NVMe side";
    reset_seam();
    nv_placed_n = nv_stops = nv_gones = nv_drops = 0;
    nv_dropped_v = nv_ans_owed = nv_ans_clean = 0;
    port = card_nvme();
    rdcu_nv_side = &nv_stub;
    rdcu_hp_ports(granted, 1);
    rdcu_hp_boot();
    run_ms(6000);
    CHECK(nv_placed_n == 1 && nv_loc == bdfOf(pz) && nv_port == granted[0] && nv_gen != 0,
          "the NVMe function given to the NVMe side with its port and generation");
    CHECK(adds == 0, "nothing given to the seam");
    nv_named_loc = nv_unnamed_loc = 0;
    rdcu_hp_act(1, RDCU_TBT_ACT_UP, 0, 0, 1, 0x0123UL);
    CHECK(nv_named_loc == 0x0123UL && nv_named_host == 1 && nv_unnamed_loc == 0, "a tunnel-up action names its bridge");
    nv_named_loc = 0;
    rdcu_hp_act(0, RDCU_TBT_ACT_DOWN, 0, 0, 1, 0x0123UL);
    CHECK(nv_unnamed_loc == 0x0123UL && nv_named_loc == 0, "a tunnel-down action takes its bridge out of the named set");
    nv_unnamed_loc = 0;
    rdcu_hp_act(0, RDCU_TBT_ACT_DOWN, 0, 0, 0, 0x0123UL);
    CHECK(nv_unnamed_loc == 0xFFFFFFFFUL && nv_named_loc == 0, "one that does not say which takes every bridge out");
    nv_unnamed_loc = 0;
    rdcu_hp_act(1, RDCU_TBT_ACT_RESYNC, 0, 0, 0, 0);
    CHECK(nv_unnamed_host == 1 && nv_unnamed_loc == 0xFFFFFFFFUL && nv_named_loc == 0, "and so does the one that says actions were lost");
    nv_unnamed_loc = 0;
    rdcu_hp_act(0, RDCU_TBT_ACT_DEEP, 0, 0, 1, 0x0123UL);
    CHECK(nv_unnamed_loc == 0 && nv_named_loc == 0, "a chained router's departure neither names nor takes out");
    /* through the production handler: a departure of an older generation
       kept from the newer placement, a stop of it given with its generation */
    rdcu_hp_event_src = inj_src;
    inject(RDCU_PCIHP_EV_GONE, nv_loc, nv_gen - 1);
    inject(RDCU_PCIHP_EV_STOP, nv_loc, nv_gen);
    run_ms(3000);
    CHECK(ninj == 0 && nv_gones == 0, "a departure of an older generation not given: the placement kept");
    CHECK(drops_of(nv_loc & 0xFFFFUL) == 0, "and nothing stopped on the newer one forgotten");
    CHECK(nv_stops == 1 && nv_stop_gen == nv_gen, "a stop of the NVMe function given to its side, its generation");
    CHECK(said("an NVMe controller: to be given to the NVMe side"), "logged");
    fig(&f);
    a0 = f.answers;
    nv_ans_owed = 1;
    nv_ans_clean = 0;
    run_ms(10);
    fig(&f);
    CHECK(f.answers == a0 && said("stop refused:"), "a stop not clean refused, not answered as stopped");
    /* the function claimed at its placement: the button asks its stop, and the
       slot keeps its power until the NVMe side has answered */
    press(port);
    CHECK(nv_stops == 2, "the button's stop given to the NVMe side");
    nv_ans_owed = 1;
    nv_ans_clean = 0;
    run_ms(8000);
    fig(&f);
    CHECK(f.answers == a0 && nv_gones == 0 && (m.N[port].SlotCtl & 0x0400UL) == 0,
          "not clean: the slot stays powered");
    /* refused for a loss before, nothing stopped (record 0052, section 10.1) */
    press(port);
    nv_ans_owed = 1;
    nv_ans_clean = -1;
    run_ms(8000);
    fig(&f);
    CHECK(nv_stops == 3 && f.answers == a0 && (m.N[port].SlotCtl & 0x0400UL) == 0 && said("data not written to a disk"),
          "refused for a loss before: the slot stays powered, the reason said");
    press(port);
    CHECK(nv_stops == 4 && (m.N[port].SlotCtl & 0x0400UL) == 0, "asked again; powered while the answer is owed");
    nv_ans_owed = 1;
    nv_ans_clean = 1;
    run_ms(8000);
    fig(&f);
    CHECK(f.answers == a0 + 1 && (m.N[port].SlotCtl & 0x0400UL) != 0, "a clean stop answered: the slot powered off");
    m.N[port].CardIn = 0;
    run_ms(3000);
    CHECK(nv_gones == 1 && nv_stops == 4, "its departure given to the NVMe side");
    m.N[port].CardIn = 1;
    m.N[port].CardAt = m.Now;
    run_ms(6000);
    CHECK(nv_placed_n == 2, "placed again, a new generation");
    rdcu_hp_down(RDCU_TB_STOP);
    dropped = 1;
    run_ms(200);
    CHECK(nv_drops == 1 && fig(&f) && f.state == 3, "the NVMe side asked to drop; not destroyed before it has");
    CHECK(nv_unnamed_loc == 0xFFFFFFFFUL && nv_unnamed_host == 0xFFFFFFFFU, "every path named taken out as the stop is asked");
    nv_unnamed_loc = 0;
    inject(RDCU_PCIHP_EV_GONE, nv_loc, nv_gen);
    nv_dropped_v = 1;
    run_ms(5);
    CHECK(nv_gones == 2, "a departure read while the handle stops told the NVMe side");
    CHECK(rdcu_hp_down_done() && fig(&f) && f.state == 4 && heap_live == 0, "destroyed once the NVMe side has dropped");
    rdcu_hp_up();
    run_ms(10);
    CHECK(fig(&f) && f.state == 1 && nv_unnamed_loc == 0, "none at its destruction nor at the next one made: the managers' new names kept");
    finish();
    rdcu_hp_event_src = RdcuPciHpEvent;
    rdcu_nv_side = 0;
}

/* a USB controller that comes to a slot whose NVMe disk is served already: the
   each side given the stop of its own function, and answered for it alone */
static void c_nvme_shared(void)
{
    struct rdcu_hp_fig f;
    unsigned long a0, sib;
    cas = "a stop asked of an NVMe disk's neighbour";
    reset_seam();
    nv_placed_n = nv_stops = nv_gones = nv_drops = 0;
    nv_dropped_v = 1;
    nv_ans_owed = nv_ans_clean = 0;
    (void)card_nvme();
    rdcu_nv_side = &nv_stub;
    rdcu_hp_ports(granted, 1);
    rdcu_hp_boot();
    run_ms(6000);
    CHECK(nv_placed_n == 1 && adds == 0, "the disk served");
    sib = nv_loc + 8;
    rdcu_hp_event_src = inj_src;
    inject(RDCU_PCIHP_EV_PLACED, sib, 9);
    inj[ninj - 1].Class = CLS_XHCI;
    inj[ninj - 1].Start = RDCU_TRUE;
    run_ms(1500);
    CHECK(adds == 1 && add_loc[0] == sib, "a USB controller placed beside it started");
    inject(RDCU_PCIHP_EV_STOP, nv_loc, nv_gen - 1);
    run_ms(1500);
    CHECK(nv_stops == 0 && said("its stop of another generation than told"), "an older generation's stop stops no disk");
    inject(RDCU_PCIHP_EV_STOP, sib, 9);
    inj[ninj - 1].Class = CLS_XHCI;
    run_ms(1500);
    CHECK(stops == 1 && nv_stops == 0, "the controller's stop stops the controller alone");
    answer(0);
    run_ms(20);
    CHECK(said("stopped: ") && nv_stops == 0, "and is answered without the disk");
    inject(RDCU_PCIHP_EV_STOP, nv_loc, nv_gen);
    run_ms(1500);
    CHECK(stops == 1 && nv_stops == 1 && nv_stop_gen == nv_gen, "the disk's stop given to the NVMe side alone");
    rdcu_hp_event_src = RdcuPciHpEvent;
    finish();
    cas = "a neighbour of an NVMe function left alone";
    reset_seam();
    nv_stops = 0;
    (void)card_nvme();
    nv_placed_ret = 2;
    rdcu_hp_ports(granted, 1);
    rdcu_hp_boot();
    run_ms(6000);
    rdcu_hp_event_src = inj_src;
    inject(RDCU_PCIHP_EV_PLACED, sib, 9);
    inj[ninj - 1].Class = CLS_XHCI;
    inj[ninj - 1].Start = RDCU_TRUE;
    run_ms(1500);
    inject(RDCU_PCIHP_EV_STOP, sib, 9);
    inj[ninj - 1].Class = CLS_XHCI;
    run_ms(1500);
    answer(0);
    run_ms(20);
    CHECK(stops == 1 && nv_stops == 0 && !said("a stop not answered yet"), "its stop answered at once");
    nv_placed_ret = 1;
    nv_placed_n = 0;
    rdcu_hp_act(0, RDCU_TBT_ACT_UP, 0, 0, 1, granted[0] + 8);
    run_ms(5);
    CHECK(nv_placed_n == 0, "another port named: not given again");
    inject(RDCU_PCIHP_EV_GONE, sib, 9);
    run_ms(1500);
    rdcu_hp_act(0, RDCU_TBT_ACT_UP, 0, 0, 1, granted[0]);
    run_ms(5);
    CHECK(nv_placed_n == 1 && nv_loc + 8 == sib, "its own port named after the placement: given again");
    rdcu_hp_event_src = RdcuPciHpEvent;
    finish();
    rdcu_nv_side = 0;
}

static void c_unload(void)
{
    cas = "the unload with a handle";
    reset_seam();
    card();
    rdcu_hp_ports(granted, 1);
    rdcu_hp_boot();
    run_ms(100);
    CHECK(rdcu_hp_shutdown() == 1 && said("not destroyed at the shut down"), "logged, nothing kept");
    finish();
}

/* ---- a refused stop (design record 0059) ---- */

/* two xHCI functions behind the port, both placed and given to the seam */
static ULONG py;
static ULONG two_card(void)
{
    ULONG port;
    mreset();
    port = mport(1, 1);
    px = madd(port, 0, 0, 0x15B51022UL, CLS_XHCI, 0);
    m.N[px].Header |= 0x800000UL;
    mbar(px, 0, 0x10000UL, 0x4UL);
    py = madd(port, 0, 1, 0x15B61022UL, CLS_XHCI, 0);
    mbar(py, 0, 0x10000UL, 0x4UL);
    m.N[port].CardIn = 1;
    m.Now = 1000;
    return port;
}
/* a press and its window; the slot's state: powered, indicator 1 on, 2 blinking */
static void press(ULONG port)
{
    m.N[port].SlotSta |= 0x1UL;
    run_ms(TBT_PCIHP_WINDOW_MS + 2000);
}
static int slot_is(ULONG port, unsigned long pic)
{
    return (m.N[port].SlotCtl & 0x0700UL) == (pic << 8);
}

/* the core asks for the stop five seconds after the press, not sooner: a
   write cache has that time too (design record 0059) */
static void c_five_seconds(void)
{
    ULONG port;
    cas = "the five seconds from the press to the stop";
    reset_seam();
    port = card();
    rdcu_hp_ports(granted, 1);
    rdcu_hp_boot();
    run_ms(6000);
    m.N[port].SlotSta |= 0x1UL;
    run_ms(4999);
    CHECK(stops == 0 && TBT_PCIHP_WINDOW_MS >= 5000, "no stop before five seconds have passed");
    run_ms(2000);
    CHECK(stops == 1, "and then asked");
    answer(0);
    run_ms(3000);
    finish();
}

static void c_keep(void)
{
    struct rdcu_hp_fig f;
    ULONG port;
    cas = "a stop refused";
    reset_seam();
    port = card();
    rdcu_hp_ports(granted, 1);
    rdcu_hp_boot();
    run_ms(6000);
    press(port);
    CHECK(stops == 1 && slot_is(port, 2), "asked, the indicator blinking");
    answer_why(0, RDCU_HPW_UNWRITTEN);
    run_ms(3000);
    CHECK(slot_is(port, 1), "the slot powered, the indicator on again");
    CHECK(said("stop refused: 01:00.0: data not written to a disk"), "logged");
    CHECK(said("the slot stays on"), "the kept event logged");
    CHECK(adds == 1 && gones == 0 && fig(&f) && f.told == 3, "nothing started again, nothing gone");
    CHECK(regens == 1 && regen_loc[0] == xloc && regen_old[0] == stop_gen[0] && regen_new[0] != stop_gen[0],
          "the seam told the function's new generation");
    press(port);
    CHECK(stops == 2 && stop_gen[1] == regen_new[0], "a later press asks again, by the new generation");
    answer(1);
    run_ms(3000);
    CHECK((m.N[port].SlotCtl & 0x0400UL) != 0 && gones == 1, "and powers off once stopped");
    CHECK(adds == 1, "no start after that");
    finish();
}

static void c_keep_two(void)
{
    ULONG port;
    unsigned long first;
    cas = "one function stopped, the other refused";
    for (first = 0; first < 2; first++) {
        reset_seam();
        port = two_card();
        rdcu_hp_ports(granted, 1);
        rdcu_hp_boot();
        run_ms(6000);
        CHECK(adds == 2, "both given to the seam");
        press(port);
        CHECK(stops == 2, "both asked");
        if (first == 0) {
            answer(0);
            run_ms(3000);
            CHECK(slot_is(port, 2), "not decided before the second answers");
            answer_why(1, RDCU_HPW_IN_USE);
        } else {
            answer_why(0, RDCU_HPW_IN_USE);
            run_ms(3000);
            CHECK(slot_is(port, 2) && adds == 2, "not decided before the second answers");
            answer(1);
        }
        run_ms(3000);
        CHECK(slot_is(port, 1), "kept on");
        CHECK(adds == 3 && add_loc[2] == stop_loc[first == 0 ? 0 : 1],
              "the function that was stopped given to the seam to start again, it alone");
        run_ms(5000);
        CHECK(adds == 3 && gones == 0, "once");
        /* a second request, by the generations the first's KEPT gave */
        press(port);
        CHECK(stops == 4, "both asked again");
        answer(2);
        answer_why(3, RDCU_HPW_IN_USE);
        run_ms(3000);
        CHECK(slot_is(port, 1) && adds == 4 && add_loc[3] == stop_loc[2],
              "the one stopped this time started again");
        finish();
    }
}

static void c_keep_late(void)
{
    struct rdcu_hp_fig f;
    ULONG port;
    unsigned long late;
    cas = "a stop the seam does not answer in time";
    for (late = 0; late < 3; late++) {
        reset_seam();
        port = card();
        rdcu_hp_ports(granted, 1);
        rdcu_hp_boot();
        run_ms(6000);
        press(port);
        run_ms(50000);
        CHECK(slot_is(port, 2), "waited for");
        run_ms(12000);
        CHECK(said("stop refused, not made in time: 01:00.0: not stopped"), "refused after the bound");
        CHECK(slot_is(port, 1) && unstops == 1, "kept on, the queued stop taken back");
        CHECK(adds == 1, "not started again while it was not answered");
        if (late == 1) {
            answer(0);                              /* the worker had begun it, and stopped it */
            run_ms(3000);
            CHECK(adds == 2 && slot_is(port, 1), "stopped late: started again");
        } else if (late == 2) {
            answer_why(0, RDCU_HPW_UNWRITTEN);
            run_ms(3000);
            CHECK(adds == 1 && slot_is(port, 1), "refused late: nothing to do");
        }
        CHECK(fig(&f) && f.told == 3, "nothing gone");
        finish();
    }
}

/* a second press while the worker still has the first: the first's stop,
   late, is remembered past the second's */
static void c_keep_late_twice(void)
{
    ULONG port;
    cas = "a second press before the late answer of the first";
    reset_seam();
    port = card();
    rdcu_hp_ports(granted, 1);
    rdcu_hp_boot();
    run_ms(6000);
    press(port);
    run_ms(62000);
    press(port);
    CHECK(stops == 2, "asked again");
    run_ms(62000);
    CHECK(slot_is(port, 1) && adds == 1, "refused again");
    answer(0);                              /* the first's, at last: it stopped the controller */
    run_ms(3000);
    CHECK(adds == 2 && slot_is(port, 1), "started again");
    finish();
    /* ... and with the second stop still open when it comes */
    reset_seam();
    port = card();
    rdcu_hp_ports(granted, 1);
    rdcu_hp_boot();
    run_ms(6000);
    press(port);
    run_ms(62000);
    press(port);
    answer(0);
    run_ms(3000);
    CHECK(adds == 1 && slot_is(port, 2), "not started while the second is open");
    answer_why(1, RDCU_HPW_OTHER);
    run_ms(3000);
    CHECK(adds == 2 && slot_is(port, 1), "started at the second's KEPT");
    finish();
    /* ... and after two bounds, with a third stop open: the first's answer is
       still known for the first's */
    reset_seam();
    port = card();
    rdcu_hp_ports(granted, 1);
    rdcu_hp_boot();
    run_ms(6000);
    press(port);
    run_ms(62000);
    press(port);
    run_ms(62000);
    press(port);
    CHECK(stops == 3, "asked a third time");
    answer(0);
    run_ms(3000);
    CHECK(adds == 1 && slot_is(port, 2), "not started while the third is open");
    answer_why(2, RDCU_HPW_OTHER);
    run_ms(3000);
    CHECK(adds == 2 && slot_is(port, 1), "started at the third's KEPT");
    finish();
}

static void c_keep_full(void)
{
    ULONG port;
    cas = "the queue full past the bound";
    reset_seam();
    port = card();
    rdcu_hp_ports(granted, 1);
    rdcu_hp_boot();
    run_ms(6000);
    seam_full = 1;
    press(port);
    run_ms(62000);
    CHECK(stops == 0 && slot_is(port, 1), "never given: refused");
    seam_full = 0;
    run_ms(3000);
    CHECK(stops == 0 && adds == 1, "not given afterwards");
    finish();
    /* ... the queue free again in the very turn after the bound */
    reset_seam();
    port = card();
    rdcu_hp_ports(granted, 1);
    rdcu_hp_boot();
    run_ms(6000);
    seam_full = 1;
    press(port);
    {
        unsigned long t;
        for (t = 0; t < 70000UL && !said("not made in time"); t++) tick();
    }
    seam_full = 0;
    run_ms(3000);
    CHECK(said("not made in time") && stops == 0, "nothing given once refused");
    finish();
    /* ... and with two functions asked a little apart (a line logged takes
       its time), the slot not decided between the two bounds */
    reset_seam();
    port = two_card();
    rdcu_hp_ports(granted, 1);
    rdcu_hp_boot();
    run_ms(6000);
    seam_full = 1;
    slow_log = 20;
    press(port);
    {
        unsigned long t;
        for (t = 0; t < 70000UL && !said("not made in time"); t++) tick();
    }
    slow_log = 0;
    seam_full = 0;
    run_ms(3000);
    /* the queue freed after the first's bound and before the second's */
    CHECK(slot_is(port, 1) && stops == 1 && stop_loc[0] != xloc, "the one refused not given");
    finish();
}

static void c_keep_stop(void)
{
    struct rdcu_hp_fig f;
    ULONG port;
    cas = "Windows' start with a request open";
    reset_seam();
    port = card();
    rdcu_hp_ports(granted, 1);
    rdcu_hp_boot();
    run_ms(6000);
    press(port);
    rdcu_hp_down(RDCU_TB_STOP);
    dropped = 1;
    run_ms(20);
    CHECK(rdcu_hp_down_done() && fig(&f) && f.state == 4, "destroyed");
    CHECK(said("stop refused while the controllers stop: 01:00.0"), "refused");
    CHECK(slot_is(port, 1), "left powered, the indicator on");
    rdcu_hp_up();
    run_ms(6000);
    CHECK(fig(&f) && f.makes == 2 && adds == 2, "made anew: the xHCI given again");
    finish();
}

static void c_keep_suspend(void)
{
    ULONG port;
    cas = "a suspend with a request open";
    reset_seam();
    port = card();
    rdcu_hp_ports(granted, 1);
    rdcu_hp_boot();
    run_ms(6000);
    press(port);
    rdcu_hp_down(RDCU_TB_SUSPEND);
    answer_why(0, RDCU_HPW_OTHER);
    run_ms(3000);
    CHECK(slot_is(port, 2), "not called while suspended");
    rdcu_hp_up();
    run_ms(3000);
    CHECK(slot_is(port, 1) && adds == 1, "the answer given after the resume");
    finish();
}

static void c_keep_gone(void)
{
    ULONG port;
    cas = "the card pulled with a request open";
    reset_seam();
    port = card();
    rdcu_hp_ports(granted, 1);
    rdcu_hp_boot();
    run_ms(6000);
    press(port);
    m.N[port].CardIn = 0;
    run_ms(3000);
    CHECK(gones == 1, "gone told");
    mark = nlines;
    run_ms(70000);
    CHECK(!said("not made in time") && !said("the slot stays on"), "nothing refused for what has left");
    finish();
    /* ... and with the seam's queue full for the removal until the controllers stop */
    reset_seam();
    port = card();
    rdcu_hp_ports(granted, 1);
    rdcu_hp_boot();
    run_ms(6000);
    press(port);
    refuse_gone = 1;
    m.N[port].CardIn = 0;
    run_ms(3000);
    mark = nlines;
    finish();
    CHECK(!said("stop refused"), "nothing refused at the stop for what has left");
}

int main(int argc, char **argv)
{
    verbose = argc > 1 && strcmp(argv[1], "-v") == 0;
    c_none();
    c_refused();
    c_arrival();
    c_kicks();
    c_button();
    c_removal();
    c_full();
    c_owed_stop();
    c_order();
    c_ehci();
    c_kept();
    c_suspend();
    c_stop();
    c_press_stopped();
    c_press_at_windows_end();
    c_unload();
    c_nvme_mixed();
    c_nvme();
    c_nvme_shared();
    c_five_seconds();
    c_keep();
    c_keep_two();
    c_keep_late();
    c_keep_late_twice();
    c_keep_full();
    c_keep_stop();
    c_keep_suspend();
    c_keep_gone();
    printf("hpmodel: %d checks, %d failed\n", nchecks, fails);
    return fails != 0 ? 1 : 0;
}
