/* tbmodel.c - src/dos/rdcutb.c, the connection managers of the Thunderbolt
   and USB4 host interfaces on DOS (design record 0034, sections 2, 3.2, 4
   and 11.3, lane D3; questions 920 to 928), with rdcutbd.c's scan, the
   services of rdcutsv.c and the contexts of rdcuctx.c, over rdc-usb-core's
   connection manager's adapter and tier A, against the core's fake fabric
   (tests/xhci98/u4_fakefab.c, a software connection manager) and its fake
   host interface with a firmware connection manager (tests/xhci98/
   tbt_fake.h). rdcuhp.c, the hot plug's side (lane D4), is linked with it:
   no port is granted here, so it makes no handle; hpmodel.c tests it.

   Written new in rdc-usb-dos; test code, not a driver of this project. Built
   for the build host with rdc-usb-core's src/include, src/usb4 and
   tests/xhci98 on the include path and not src/dos, linked with rdcuswt.asm
   assembled for the build host. The test stands for rdcuplt.h (the fabric's
   or the firmware model's registers behind the window, a clock in
   microseconds that the stalls and the timer calls move, the models'
   memory as the DMA pages, configuration space of the host interfaces with
   BAR0's probe answered) and for the seam's timer entry, which calls
   rdcu_tb_run once a millisecond. The view of RDCU_FN_TBTREE (lane D6;
   src/common/rdcutbn.c linked) is asked before the handle is made, after a
   software start and after a firmware start: where rdc-usb-core's rdcutbt.h
   has its view (contract 0.17) the routers or the firmware's mode follow the
   host node, else the host node alone, marked as built without the view. A
   failed check prints FAILED and the run exits 1. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../src/dos/rdcutsv.h"
#include "../../src/dos/rdcutbd.h"
#include "../../src/dos/rdcutbo.h"
#include "u4_fakefab.h"
#include "tbt_fake.h"
/* the interface's nodes of RDCU_FN_TBTREE (lane D6); rdcuhost.h's statuses of the
   same names are not used here */
#undef RDCU_E_BUSY
#undef RDCU_E_IO
#include "rdcuapi.h"

#if !defined(__WATCOMC__) && !defined(__cdecl)
#define __cdecl
#endif

static int fails, checks;
static const char *cas = "";
#define CHECK(c, what) do { checks++; if (!(c)) { fails++; printf("FAILED %s: %s (line %d)\n", cas, what, __LINE__); } } while (0)

void __cdecl rdcu_work_body(void);
void __cdecl rdcu_work_body(void)
{
    printf("FAILED: the seam worker's body entered\n");
    exit(1);
}

/* ---- rdcuplt.h over the models ---- */

#define LOC_A       0x0A00UL            /* 0A:00.0, the host interface */
#define LOC_B       0x0B00UL            /* 0B:00.0, one whose BAR0 lies above 4 GB */
#define LOC_P       0x0C00UL            /* 0C:00.0, a function of another kind */
#define BAR_SIZE    0x40000UL

static FAB F;
static int use_fw;
static unsigned char Bar[16];           /* its address alone: the model answers */
static unsigned long scan_missed;       /* functions past the scan's, rdcu_tb_scan */
static unsigned long now_us = 9000000UL, call_t0, budget_us = 2000UL;
static unsigned long deferred_runs, deferred_off, deferred_nest, in_deferred;
static long heap_live;
static unsigned long dma_live, dma_bad, reg_bad, kept_calls;
static unsigned long map_phys, map_len, maps;
static unsigned char cfg[3][256];
static int bar_probe[3];                /* all ones written to 10h: its size answered */
static char lines[256][160];
static unsigned nlines, mark;

static int fidx(unsigned long loc)
{
    return loc == LOC_A ? 0 : loc == LOC_B ? 1 : loc == LOC_P ? 2 : -1;
}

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
    unsigned long base = use_fw ? FAKE_PHYS : FAB_PHYS, bytes = use_fw ? FAKE_MEM_BYTES : FAB_MEM_BYTES;
    void *m = use_fw ? (void *)fakeMem() : fabMem(&F);
    if (dma_live || size > bytes || (base & (align - 1)) != 0) {
        dma_bad++;
        return 0;
    }
    dma_live = 1;
    *phys = base;
    memset(m, 0, size);
    return m;
}
void rdcu_plt_dma_free(void *p, unsigned long size)
{
    (void)size;
    if (p != (use_fw ? (void *)fakeMem() : fabMem(&F)) || !dma_live) dma_bad++;
    dma_live = 0;
}
void rdcu_plt_dma_keep(void) { kept_calls++; }

static void advance(unsigned long us)
{
    now_us += us;
    if (use_fw) fakeStall(NULL, us);
    else F.Host.Stall(&F, us);
}
unsigned long rdcu_plt_ms(void) { return now_us / 1000UL; }
unsigned long rdcu_plt_ticks(void) { return now_us; }
unsigned long rdcu_plt_khz(void) { return 1000UL; }
void rdcu_plt_stall(unsigned long us) { advance(us); }
int rdcu_plt_log(const char *line)
{
    if (nlines < 256) {
        strncpy(lines[nlines], line, sizeof(lines[0]) - 1);
        lines[nlines][sizeof(lines[0]) - 1] = 0;
        nlines++;
    }
    return 1;
}
unsigned long rdcu_plt_cfg_read(unsigned long loc, unsigned long off, unsigned long len)
{
    unsigned long v = 0, k;
    int i = fidx(loc);
    if (i < 0 || off + len > 256) return len == 4 ? 0xFFFFFFFFUL : len == 2 ? 0xFFFFUL : 0xFFUL;
    if (off == 0x10 && len == 4 && bar_probe[i]) return ~(BAR_SIZE - 1UL) & 0xFFFFFFFFUL;
    for (k = 0; k < len; k++) v |= (unsigned long)cfg[i][off + k] << (8 * k);
    return v;
}
void rdcu_plt_cfg_write(unsigned long loc, unsigned long off, unsigned long len, unsigned long val)
{
    unsigned long k;
    int i = fidx(loc);
    if (i < 0 || off + len > 256) return;
    if (off == 0x10 && len == 4) bar_probe[i] = val == 0xFFFFFFFFUL;
    for (k = 0; k < len; k++) cfg[i][off + k] = (unsigned char)(val >> (8 * k));
}
unsigned long rdcu_plt_pci_last(void) { return 255; }
void rdcu_plt_pci_raise(unsigned long bus) { (void)bus; }
volatile void *rdcu_plt_map(unsigned long phys, unsigned long len)
{
    map_phys = phys;
    map_len = len;
    maps++;
    return Bar;
}
unsigned long rdcu_plt_rd32(volatile void *base, unsigned long off)
{
    if (base != (volatile void *)Bar) reg_bad++;
    return use_fw ? fakeRead32(NULL, off) : F.Host.Read32(&F, off);
}
void rdcu_plt_wr32(volatile void *base, unsigned long off, unsigned long val)
{
    if (base != (volatile void *)Bar) reg_bad++;
    if (use_fw) fakeWrite32(NULL, off, val);
    else F.Host.Write32(&F, off, val);
}
/* the seam's deferred run inside a wait: only on a handle's own stack,
   never inside another */
void rdcu_plt_deferred(void)
{
    if (in_deferred) deferred_nest++;
    in_deferred = 1;
    deferred_runs++;
    if (rdcu_ctx_current() == 0) deferred_off++;
    in_deferred = 0;
}
int rdcu_plt_budget_spent(void) { return now_us - call_t0 >= budget_us; }
static unsigned long budget_starts;
void rdcu_plt_budget_start(void)
{
    call_t0 = now_us;
    budget_starts++;
}

/* ---- the firmware's answers (tbt_fake.h): Alpine Ridge's bind, as rdc-usb-core's
   tests/host/test_tbt_adapt.c gives them ---- */
static unsigned long fw_ready;
static void fw_tx(FAKE *fk, unsigned long pdf, const unsigned long *dw, unsigned long words)
{
    unsigned long r[4];
    (void)fk;
    if (pdf == TBT_PDF_READ) {
        r[0] = dw[0] | 0x80000000UL;
        r[1] = dw[1];
        r[2] = dw[2] | (3UL << 19);
        r[3] = 0x15C08086UL;
        fakeQueue(TBT_PDF_READ, r, 4, 100, 0);
        return;
    }
    if (pdf != TBT_PDF_ICM_CMD || words < 1) return;
    if ((dw[0] & 0xFF) == 0x03) {
        fw_ready++;
        r[0] = 0x0100e203UL;
        r[1] = 0x28010b60UL;
        fakeQueue(TBT_PDF_ICM_RESP, r, 2, 6000, 0);
    }
}

/* ---- the hot plug's side (lane D4): the actions given ---- */
static unsigned long acts, acts_up, act_bad;
static void act(unsigned host, unsigned long kind, unsigned long flags, unsigned long port, int map_valid,
                unsigned long map_rid)
{
    (void)flags; (void)port; (void)map_valid; (void)map_rid;
    if (host != 0) act_bad++;
    acts++;
    if (kind == RDCU_TBT_ACT_UP) acts_up++;
}

/* ---- the seam's side of the hot plug (rdcuusb.c; lane D4): no port is
   granted here, so none of it is to be called ---- */
static unsigned long seam_hp_calls;
int rdcu_hp_add(unsigned long loc, unsigned long gen, unsigned long id, unsigned long cls)
{
    (void)loc; (void)gen; (void)id; (void)cls;
    seam_hp_calls++;
    return 0;
}
int rdcu_hp_stop(unsigned long loc, unsigned long gen)
{
    (void)loc; (void)gen;
    seam_hp_calls++;
    return 0;
}
void rdcu_stopped_gone(RDCU_U32 bdf) { (void)bdf; seam_hp_calls++; }
int rdcu_hp_gone(unsigned long loc, unsigned long gen)
{
    (void)loc; (void)gen;
    seam_hp_calls++;
    return 0;
}
void rdcu_hp_regen(unsigned long loc, unsigned long gen, unsigned long now) { (void)loc; (void)gen; (void)now; seam_hp_calls++; }
int rdcu_hp_unstop(unsigned long loc, unsigned long gen) { (void)loc; (void)gen; seam_hp_calls++; return 0; }
int rdcu_hp_answer(unsigned long *loc, unsigned long *gen, unsigned long *why)
{
    (void)loc; (void)gen; (void)why;
    return 0;
}
void rdcu_hp_drop(void) { seam_hp_calls++; }
int rdcu_hp_dropped(void) { return 1; }

/* ---- rdcuosc.c's entries (lane D7; oscmodel.c tests that unit): while
   osc_on every host interface is taken for an ASM4242, and the handover's
   run waits osc_waits times 10 ms on the handle's context, as its
   exchanges wait; whether a start was asked before it is counted ---- */
static int osc_on;
static unsigned long osc_runs, osc_owed_at_run, osc_waits = 30;
static int fig(struct rdcu_tb_fig *f);
int rdcu_osc_wanted(unsigned long id)
{
    (void)id;
    return osc_on;
}
void rdcu_osc_run(unsigned long nhi, rdcu_osc_sleep_fn sleep, void *arg, struct rdcu_osc *o)
{
    struct rdcu_tb_fig f;
    unsigned long i;
    (void)nhi;
    memset(o, 0, sizeof(*o));
    osc_runs++;
    if (fig(&f) && f.owed != 0) osc_owed_at_run++;
    for (i = 0; i < osc_waits; i++) sleep(arg, 10);
}

/* ---- the seam's timer entry ---- */

static void tick(void)
{
    advance(1000UL);
    rdcu_tb_run();
}

static int fig(struct rdcu_tb_fig *f)
{
    memset(f, 0, sizeof(*f));
    return rdcu_tb_figures(0, f);
}

static void ticks(unsigned long ms)
{
    while (ms--) tick();
}

/* the line logged since the mark that holds s */
static int said(const char *s)
{
    unsigned i;
    for (i = mark; i < nlines; i++)
        if (strstr(lines[i], s) != NULL) return 1;
    return 0;
}

static int switch_line(const char *expected)
{
    unsigned i, count = 0;
    for (i = mark; i < nlines; i++) {
        if (strncmp(lines[i], "dos: tbt: switches:", sizeof("dos: tbt: switches:") - 1) != 0) continue;
        if (strcmp(lines[i], expected) != 0) return 0;
        count++;
    }
    return count == 1;
}

/* the case's handle stopped and torn down, nothing of it left */
static void finish(void)
{
    struct rdcu_tb_fig f;
    unsigned long t;
    budget_us = 2000UL;
    rdcu_tb_down(RDCU_TB_STOP);
    for (t = 0; t < 30000 && !rdcu_tb_down_done(); t++) tick();
    CHECK(fig(&f) && f.state == 3 && heap_live == 0 && dma_live == 0, "the case's handle torn down, nothing left");
}

static void put32(int i, unsigned off, unsigned long v)
{
    int k;
    for (k = 0; k < 4; k++) cfg[i][off + k] = (unsigned char)(v >> (8 * k));
}
static unsigned long get32(int i, unsigned off)
{
    return (unsigned long)cfg[i][off] | (unsigned long)cfg[i][off + 1] << 8 |
           (unsigned long)cfg[i][off + 2] << 16 | (unsigned long)cfg[i][off + 3] << 24;
}

/* the host interface at 0A:00.0: a software one on the fabric (an AMD USB4
   host), or Alpine Ridge under its firmware; its memory decoding off as
   found, so that the probe's turning it on shows */
static void setup_options(int fw, int dev, unsigned opts2, int hotplug)
{
    unsigned long locs[3] = { LOC_A, LOC_B, LOC_P };
    memset(cfg, 0xFF, sizeof(cfg));
    memset(bar_probe, 0, sizeof(bar_probe));
    use_fw = fw;
    if (fw) {
        fakeReset();
        g_fake.OnTx = fw_tx;
        fw_ready = 0;
        put32(0, 0x00, 0x15BF8086UL);
        put32(0, 0x08, 0x08800000UL);
    } else {
        fabInit(&F);
        fabHostMinimal(&F);
        if (dev) fabPlug(&F, 1, fabDevice(&F, dev));
        put32(0, 0x00, 0x16681022UL);
        put32(0, 0x08, 0x0C034000UL);
    }
    put32(0, 0x04, 0x00100000UL);       /* Status: a capabilities list; Command 0 */
    put32(0, 0x0C, 0x00000000UL);
    put32(0, 0x10, 0xE0000000UL);
    put32(0, 0x14, 0x00000000UL);
    put32(0, 0x2C, 0x00001022UL);
    put32(0, 0x34, 0x00000000UL);
    /* a second USB4 host interface whose 64-bit BAR0 lies above 4 GB */
    put32(1, 0x00, 0x16691022UL);
    put32(1, 0x04, 0x00100000UL);
    put32(1, 0x08, 0x0C034000UL);
    put32(1, 0x0C, 0x00000000UL);
    put32(1, 0x10, 0x0000000CUL);
    put32(1, 0x14, 0x00000001UL);
    put32(1, 0x2C, 0x00001022UL);
    put32(1, 0x34, 0x00000000UL);
    /* a function of no interest: a network controller */
    put32(2, 0x00, 0x10D38086UL);
    put32(2, 0x08, 0x02000000UL);
    put32(2, 0x0C, 0x00000000UL);
    if (hotplug) {
        /* Replace it with a root port with an empty hot-plug slot. */
        memset(cfg[2], 0, sizeof(cfg[2]));
        put32(2, 0x00, 0x15EF8086UL);
        put32(2, 0x04, 0x00100000UL);
        put32(2, 0x08, 0x06040000UL);
        put32(2, 0x0C, 0x00010000UL);
        put32(2, 0x18, 0x000D0D0CUL); /* primary, secondary, subordinate */
        put32(2, 0x34, 0x50);
        put32(2, 0x50, 0x01420010UL); /* root port, Slot Implemented */
        put32(2, 0x64, 0x00000060UL); /* Hot-Plug Capable */
    }
    dma_live = dma_bad = reg_bad = kept_calls = 0;
    deferred_runs = deferred_off = deferred_nest = 0;
    acts = acts_up = act_bad = 0;
    rdcu_tb_act = act;
    budget_us = 2000UL;
    mark = nlines = 0;
    rdcu_tbo_apply(opts2);
    rdcu_tb_scan(locs, 3, scan_missed);
}

static void setup(int fw, int dev)
{
    setup_options(fw, dev, 0, 0);
}

/* until the handle's start ended, at most ms of timer calls */
static int boot(unsigned long ms)
{
    unsigned long t;
    rdcu_tb_boot();
    for (t = 0; t < ms && rdcu_tb_starting(); t++) tick();
    return !rdcu_tb_starting();
}

/* the view (lane D6): the nodes into tv, their count */
static struct rdcu_tbnode tv[64];
static unsigned view(void)
{
    unsigned n;
    memset(tv, 0x5A, sizeof(tv));
    n = rdcu_tb_view(tv, 64);
    CHECK(rdcu_tb_view(0, 0) == n, "the view counted with no buffer as it is written");
    return n;
}

/* the view asked between the handle's calls, once its call is not parked */
static unsigned view_idle(void)
{
    struct rdcu_tb_fig f;
    unsigned long t;
    for (t = 0; t < 20000 && fig(&f) && f.parked; t++) tick();
    CHECK(fig(&f) && !f.parked, "the handle's call not parked");
    return view();
}

static void t_scan(void)
{
    struct rdcu_tb_fig f;
    cas = "the scan";
    setup(0, 0);
    CHECK(said("dos: tbt: host interface at 0a:00.0 (1022:1668, class 0c0340") && said("): served"),
          "the host interface logged with its place, ids and class, served");
    CHECK(said("host interface at 0b:00.0") && said("BAR0 above 4 GB: left alone"), "one above 4 GB logged and left");
    CHECK(!said("0c:00.0"), "a function of another kind not named");
    CHECK(!said("dos: tbt: switches:"), "no switch line for the default word");
    CHECK(said("0 hot plug capable port(s) found"), "the ports counted");
    CHECK(said("dos: pcihp: 0 port(s) granted to the hot plug"), "no port granted: no hot plug (lane D4)");
    CHECK(rdcu_tb_figures(0, &f) == 1 && f.state == 0 && rdcu_tb_figures(1, &f) == 0, "one handle to be made, none yet");
    CHECK(!rdcu_tb_starting(), "no start before the boot loop asks");
    ticks(5);
    CHECK(fig(&f) && f.state == 0 && maps == 0, "nothing made by the timer before it");
    CHECK(view() == 1 && tv[0].type == RDCU_TN_HOST && tv[0].tunnel == RDCU_TV_NOHANDLE,
          "view: the served host interface alone (not the one above 4 GB), no handle yet");
    CHECK(tv[0].route_lo == LOC_A && tv[0].vendor == 0x1022 && tv[0].device == 0x1668 && tv[0].flags == 0,
          "view: its location and ids from the scan");
}

static void t_software(void)
{
    struct rdcu_tb_fig f;
    unsigned long t0;
    cas = "a software start in the boot loop";
    setup(0, FAB_DEV_TBT3_DOCK);
    budget_us = 100UL;                  /* the stalls before a sleep spend it: the start parks */
    maps = 0;
    budget_starts = 0;
    CHECK(boot(20000), "the start ended within the bound of the model");
    CHECK(budget_starts != 0, "the handles' run given a budget of its own");
    budget_us = 2000UL;
    CHECK(fig(&f) && f.state == 1 && f.starts == 1, "the handle made and live");
    CHECK(said("start ended: 00000000, the software one"), "the software connection manager");
    CHECK(f.parks != 0 && deferred_runs != 0 && deferred_off == 0 && deferred_nest == 0,
          "the start parked; its waits ran the deferred run on the handle's stack, never nested");
    CHECK(maps == 1 && map_phys == 0xE0000000UL && map_len == BAR_SIZE && f.len == BAR_SIZE,
          "BAR0 mapped at its size by the probe");
    CHECK(get32(0, 0x10) == 0xE0000000UL && (get32(0, 0x04) & 2UL) != 0 && said("memory decoding turned on"),
          "the probe wrote BAR0 back and left the memory decoding on, logged");
    CHECK(said("handle made: BAR0 e0000000, 256 KB; work stack"), "the handle's needs logged");
    t0 = acts;
    ticks(3000);
    CHECK(fig(&f) && f.calls > 2 && f.passes >= 1, "polled from the timer");
    CHECK(f.actions == acts && act_bad == 0, "every action given to the hot plug's side, by its host interface");
    CHECK(acts_up >= 1, "the dock's PCI Express tunnel up given");
    {
        unsigned n = view_idle(), k, routers = 0;
#ifdef RDCU_TBT_VIEW_VERSION
        CHECK(tv[0].tunnel == RDCU_TV_WHOLE && tv[0].flags == ((RDCU_TM_SOFTWARE << RDCU_TNF_MODESHIFT) | RDCU_TNF_ACTIVE),
              "view: the software connection manager's, whole");
        for (k = 1; k < n && k < 64; k++) routers += tv[k].type == RDCU_TN_ROUTER;
        CHECK(n >= 3 && tv[1].type == RDCU_TN_ROUTER && tv[1].depth == 0 && routers >= 2,
              "view: the host router first, the dock's router after it");
#else
        (void)k;
        (void)routers;
        CHECK(n == 1 && tv[0].tunnel == RDCU_TV_NOTBUILT, "view: the host alone; the core has no view");
#endif
        CHECK(n >= 1 && tv[0].type == RDCU_TN_HOST && ((unsigned char *)&tv[n < 64 ? n : 63])[0] == (n < 64 ? 0x5A : tv[63].type),
              "view: the host first, nothing past the answer");
    }
    printf("tbmodel: software: %lu calls, %lu parks, %lu actions (%lu up), %lu deferred runs; %lu before the polls\n",
           f.calls, f.parks, f.actions, acts_up, deferred_runs, t0);
    CHECK(reg_bad == 0 && dma_bad == 0, "registers through the window, the block from the pages");
    finish();
}

/* /NOTBPCIE's software setting (record 0034, section 6; question 968). */
static void t_notbpcie(void)
{
    struct rdcu_tb_fig f;
    cas = "/NOTBPCIE: the software start with no PCI Express tunnel";
    setup_options(0, FAB_DEV_TBT3_DOCK, RDCU_TBO_NOTBPCIE, 0);
    CHECK(switch_line("dos: tbt: switches: /NOTBPCIE"), "the switch logged at loading");
    CHECK(boot(20000), "the start ended within the bound of the model");
    CHECK(fig(&f) && f.state == 1 && said("start ended: 00000000, the software one"), "the handle made and live");
    ticks(3000);
    CHECK(fig(&f) && f.passes >= 1 && f.actions == acts && act_bad == 0, "polled; every action given to the hot plug's side");
    CHECK(acts_up == 0, "no PCI Express tunnel up given");
    finish();
}

static void t_notbusb(void)
{
    cas = "USB4 dock with the default tunnel settings";
    setup(0, FAB_DEV_USB4);
    CHECK(boot(20000), "the start ended");
    ticks(3000);
    CHECK(fabUsb3Up(&F, 1) && acts_up != 0, "both tunnels come up by default");
    {
        /* Windows' start with an offer (record 0034, section 4.5) */
        struct rdcu_tb_fig f;
        struct rdcu_hp_fig h;
        unsigned long n;
        rdcu_tb_down(RDCU_TB_HANDOVER);
        for (n = 0; n < 30000 && !rdcu_tb_down_done(); n++) tick();
        CHECK(fig(&f) && f.state == 3 && f.carry, "the connection manager stopped, what it hands on kept");
        CHECK(!rdcu_hp_figures(&h) || h.state != 3, "the hot plug not destroyed");
        CHECK(fabUsb3Up(&F, 1), "the dock's USB3 tunnel stays up under Windows");
        rdcu_tb_up();
        CHECK(boot(20000), "the start after Windows ended");
        CHECK(fabUsb3Up(&F, 1), "and after the start anew");
    }
    finish();

    cas = "/NOTBUSB: the USB4 dock keeps its PCI Express tunnel";
    setup_options(0, FAB_DEV_USB4, RDCU_TBO_NOTBUSB, 0);
    CHECK(switch_line("dos: tbt: switches: /NOTBUSB"), "the switch logged at loading");
    CHECK(boot(20000), "the start ended");
    ticks(3000);
    CHECK(!fabUsb3Up(&F, 1) && acts_up != 0, "only the PCI Express tunnel comes up");
    finish();
}

static void t_hotplug_switches(void)
{
    struct rdcu_tb_fig f;
    unsigned long t;

    cas = "/NOTB: no host handle or implicit hot plug grant";
    maps = 0;
    setup_options(1, 0, RDCU_TBO_NOTB, 1);
    CHECK(switch_line("dos: tbt: switches: /NOTB"), "the switch logged at loading");
    CHECK(said("1 hot plug capable port(s) found") && !rdcu_hp_wanted(), "the port found but left alone");
    CHECK(boot(20000), "nothing holds the boot wait");
    CHECK(!fig(&f) && maps == 0 && fw_ready == 0 && get32(0, 0x04) == 0x00100000UL,
          "the host has no handle, mapping or change to its command register");

    cas = "/NOTB and /PCIHP: watch the slot with the host left alone";
    setup_options(1, 0, RDCU_TBO_NOTB | RDCU_TBO_PCIHP, 1);
    CHECK(switch_line("dos: tbt: switches: /NOTB /PCIHP"), "both switches logged on the same line");
    CHECK(rdcu_hp_wanted() && said("1 port(s) granted to the hot plug: 0c:00.0"), "the root port granted");
    CHECK(boot(20000), "the boot pass ended");
    CHECK(said("dos: pcihp: handle made over 1 port(s)") && !fig(&f) && maps == 0 && fw_ready == 0,
          "only the hot plug handle starts");
    rdcu_tb_down(RDCU_TB_STOP);
    for (t = 0; t < 30000 && !rdcu_tb_down_done(); t++) tick();
    CHECK(rdcu_tb_down_done() && heap_live == 0 && dma_live == 0, "the hot plug handle torn down");
}

/* the power gate: a suspend asked while the start's pass is parked waits for
   the pass, then is asked, driven to its end; the resume after it */
static void t_gate(void)
{
    struct rdcu_tb_fig f;
    unsigned long t;
    int asked_in_pass = 0;
    cas = "the power gate";
    setup(0, FAB_DEV_USB4);
    budget_us = 50UL;
    rdcu_tb_boot();
    for (t = 0; t < 5000; t++) {
        tick();
        if (fig(&f) && f.parked && f.gate) break;
    }
    CHECK(f.parked && f.gate && (f.owed & (1UL << RDCU_TBT_ASK_START)), "the start's pass parked, the gate held");
    rdcu_tb_down(RDCU_TB_SUSPEND);
    CHECK(!rdcu_tb_down_done(), "the suspend not done while the pass is parked");
    for (t = 0; t < 20000 && rdcu_tb_starting(); t++) {
        tick();
        fig(&f);
        if ((f.owed & (1UL << RDCU_TBT_ASK_SUSPEND)) && (f.owed & (1UL << RDCU_TBT_ASK_START))) asked_in_pass = 1;
    }
    CHECK(!asked_in_pass, "no suspend asked while the start's end was owed");
    budget_us = 2000UL;
    for (t = 0; t < 20000 && !rdcu_tb_down_done(); t++) tick();
    CHECK(rdcu_tb_down_done() && fig(&f) && f.state == 2 && f.owed == 0, "the suspend asked after the start, ended");
    CHECK(said("suspend ended: 00000000"), "its end read");
    mark = nlines;
    rdcu_tb_up();
    for (t = 0; t < 20000 && !said("resume ended"); t++) tick();
    CHECK(said("resume ended: 00000000") && fig(&f) && f.state == 1, "the resume asked at the start, ended, live");
    ticks(500);
    CHECK(fig(&f) && f.state == 1 && f.owed == 0, "polling again");
    finish();
}

/* a suspend that finds a poll pass parked: the pass first */
static void t_poll_parked(void)
{
    struct rdcu_tb_fig f, f0;
    unsigned long t;
    int asked_parked = 0;
    cas = "a suspend that finds a poll pass parked";
    setup(0, FAB_DEV_USB4);
    CHECK(boot(20000), "started");
    budget_us = 1UL;                    /* every wait of a poll parks */
    for (t = 0; t < 5000; t++) {
        tick();
        if (fig(&f) && f.parked && f.owed == 0) break;
    }
    CHECK(f.parked && f.owed == 0, "a poll pass parked, no ask owed");
    rdcu_tb_down(RDCU_TB_SUSPEND);
    rdcu_tb_run();                      /* the same millisecond: the parked poll not due */
    CHECK(fig(&f) && !(f.owed & (1UL << RDCU_TBT_ASK_SUSPEND)), "the suspend not asked beside the parked poll");
    /* a turn that finds the poll parked asks nothing: the ask is made before
       the call, so the suspend owed after such a turn was asked beside it */
    for (t = 0; t < 20000 && !rdcu_tb_down_done(); t++) {
        fig(&f0);
        tick();
        fig(&f);
        if (f0.parked && !(f0.owed & (1UL << RDCU_TBT_ASK_SUSPEND)) && (f.owed & (1UL << RDCU_TBT_ASK_SUSPEND)))
            asked_parked = 1;
    }
    CHECK(!asked_parked, "not asked inside the parked poll");
    CHECK(rdcu_tb_down_done() && fig(&f) && f.state == 2, "suspended after the poll's pass");
    budget_us = 2000UL;
    rdcu_tb_up();
    for (t = 0; t < 20000 && !(fig(&f) && f.state == 1 && f.owed == 0); t++) tick();
    CHECK(f.state == 1 && f.owed == 0, "resumed");
    finish();
}

/* a stop that comes while a suspend's pass is parked: not done before the
   teardown, and a start that comes before the teardown made after it */
static void t_suspend_then_stop(void)
{
    struct rdcu_tb_fig f;
    unsigned long t;
    int early = 0;
    cas = "a stop while a suspend's pass is parked";
    setup(0, FAB_DEV_USB4);
    CHECK(boot(20000), "started");
    budget_us = 1UL;
    rdcu_tb_down(RDCU_TB_SUSPEND);
    for (t = 0; t < 5000; t++) {
        tick();
        if (fig(&f) && f.parked && (f.owed & (1UL << RDCU_TBT_ASK_SUSPEND))) break;
    }
    CHECK(f.parked && (f.owed & (1UL << RDCU_TBT_ASK_SUSPEND)), "the suspend's pass parked");
    rdcu_tb_down(RDCU_TB_STOP);
    budget_us = 2000UL;
    for (t = 0; t < 30000 && !rdcu_tb_down_done(); t++) {
        tick();
        if (rdcu_tb_down_done() && fig(&f) && f.state != 3) early = 1;
    }
    CHECK(!early && fig(&f) && f.state == 3, "the stop done only at the teardown, after the suspend ended");
    CHECK(said("suspend ended") && said("stop ended") && said("torn down"), "both ends read, then the teardown");
    /* again, the start coming before the teardown */
    setup(0, FAB_DEV_USB4);
    CHECK(boot(20000), "started again");
    budget_us = 1UL;
    rdcu_tb_down(RDCU_TB_SUSPEND);
    for (t = 0; t < 5000; t++) {
        tick();
        if (fig(&f) && f.parked && (f.owed & (1UL << RDCU_TBT_ASK_SUSPEND))) break;
    }
    rdcu_tb_down(RDCU_TB_STOP);
    rdcu_tb_up();
    budget_us = 2000UL;
    for (t = 0; t < 40000 && !(fig(&f) && f.starts == 2 && f.state == 1 && f.owed == 0); t++) tick();
    CHECK(f.starts == 2 && f.state == 1, "the start that came before the teardown made after it");
    finish();
}

/* a suspend after the start that follows a suspend: a resume not yet asked
   given up, one on its way followed by the suspend */
static void t_suspend_again(void)
{
    struct rdcu_tb_fig f;
    unsigned long t;
    cas = "a suspend while a resume is queued or on its way";
    setup(0, FAB_DEV_USB4);
    CHECK(boot(20000), "started");
    rdcu_tb_down(RDCU_TB_SUSPEND);
    for (t = 0; t < 20000 && !rdcu_tb_down_done(); t++) tick();
    CHECK(fig(&f) && f.state == 2, "suspended");
    rdcu_tb_up();
    CHECK(fig(&f) && f.want == RDCU_TBT_ASK_RESUME, "the resume queued");
    rdcu_tb_down(RDCU_TB_SUSPEND);
    CHECK(rdcu_tb_down_done() && fig(&f) && f.state == 2 && f.want == 0, "the queued resume given up: suspended still");
    ticks(50);
    CHECK(fig(&f) && f.state == 2 && f.owed == 0, "nothing asked");
    budget_us = 1UL;
    rdcu_tb_up();
    for (t = 0; t < 5000; t++) {
        tick();
        if (fig(&f) && f.parked && (f.owed & (1UL << RDCU_TBT_ASK_RESUME))) break;
    }
    CHECK(f.parked && (f.owed & (1UL << RDCU_TBT_ASK_RESUME)), "the resume's pass parked");
    rdcu_tb_down(RDCU_TB_SUSPEND);
    rdcu_tb_down(RDCU_TB_SUSPEND);
    CHECK(!rdcu_tb_down_done(), "the suspend owed after the resume");
    budget_us = 2000UL;
    mark = nlines;
    for (t = 0; t < 30000 && !rdcu_tb_down_done(); t++) tick();
    CHECK(rdcu_tb_down_done() && fig(&f) && f.state == 2 && said("resume ended") && said("suspend ended"),
          "resumed, then suspended again");
    finish();
}

/* a stop asked while the start's pass is parked; the teardown */
/* the NVMe side as a teardown sees it: its named paths taken out */
static unsigned long sv_unnamed_n, sv_unnamed_loc;
static unsigned un_survey(const unsigned long *locs, unsigned n, unsigned long *ports, unsigned np, int whole)
{
    (void)whole;
    (void)locs;
    (void)n;
    (void)ports;
    return np;
}
static int un_cm_off(unsigned long loc) { (void)loc; return 0; }
static int un_placed(unsigned long loc, unsigned long gen, unsigned long port, unsigned long id)
{
    (void)loc; (void)gen; (void)port; (void)id;
    return 1;
}
static int un_ev(unsigned long loc, unsigned long gen) { (void)loc; (void)gen; return 1; }
static int un_answer(unsigned long *loc, unsigned long *gen, int *clean) { (void)loc; (void)gen; (void)clean; return 0; }
static void un_drop(void) {}
static int un_dropped(void) { return 1; }
static void un_named(unsigned host, unsigned long loc) { (void)host; (void)loc; }
static void sv_unnamed(unsigned host, unsigned long loc)
{
    if (host != 0) return;
    sv_unnamed_n++;
    sv_unnamed_loc = loc;
}
static const struct rdcu_nv_side un_side = { un_survey, un_cm_off, un_placed, un_ev, un_ev, un_answer, un_drop,
                                             un_dropped, un_named, sv_unnamed };

static void t_stop_parked(void)
{
    struct rdcu_tb_fig f;
    unsigned long t;
    long heap0 = heap_live;
    cas = "a stop asked while an ask's pass is parked";
    setup(0, FAB_DEV_USB4);
    budget_us = 50UL;
    rdcu_tb_boot();
    for (t = 0; t < 5000; t++) {
        tick();
        if (fig(&f) && f.parked && f.gate) break;
    }
    CHECK(f.parked && f.gate, "the start's pass parked");
    rdcu_tb_down(RDCU_TB_STOP);
    tick();
    CHECK(fig(&f) && (f.owed & (1UL << RDCU_TBT_ASK_STOP)), "the stop asked at once, inside the gate");
    budget_us = 2000UL;
    sv_unnamed_n = 0;
    sv_unnamed_loc = 0;
    rdcu_nv_side = &un_side;
    for (t = 0; t < 30000 && !rdcu_tb_down_done(); t++) tick();
    rdcu_nv_side = 0;
    CHECK(rdcu_tb_down_done() && fig(&f) && f.state == 3, "torn down");
    CHECK(sv_unnamed_n == 1 && sv_unnamed_loc == 0xFFFFFFFFUL, "the teardown takes every named path out of the NVMe side's set");
    CHECK(said("stop ended: 00000000") && said("torn down"), "the stop's end read, then the teardown");
    CHECK(heap_live == heap0 && dma_live == 0 && dma_bad == 0 && kept_calls == 0,
          "the state, its work stack and its block given back");
    CHECK(!rdcu_tb_shutdown(), "nothing kept at the unload after the teardown");
}

/* a stop for Windows that hands its tunnels on keeps the paths named: the next
   instance keeps a standing tunnel and names it no second time */
static void t_handover_names(void)
{
    struct rdcu_tb_fig f;
    unsigned long t;
    cas = "the names over Windows' start";
    setup(0, FAB_DEV_USB4);
    CHECK(boot(20000), "started");
    ticks(1000);
    sv_unnamed_n = 0;
    rdcu_nv_side = &un_side;
    rdcu_tb_down(RDCU_TB_HANDOVER);
    for (t = 0; t < 30000 && !rdcu_tb_down_done(); t++) tick();
    rdcu_nv_side = 0;
    CHECK(fig(&f) && f.state == 3 && f.carry, "torn down, what it handed on kept");
    CHECK(sv_unnamed_n == 0, "no named path taken out of the NVMe side's set");
    finish();
}

/* Windows' start (1605h) and end (1606h): stopped, torn down, what it hands on
   kept; a new handle at the end with it */
static void t_carry(void)
{
    struct rdcu_tb_fig f;
    unsigned long t;
    cas = "the stop at 1605h and the start at 1606h";
    setup(0, FAB_DEV_USB4);
    CHECK(boot(20000), "started");
    ticks(1000);
    rdcu_tb_down(RDCU_TB_STOP);
    rdcu_tb_down(RDCU_TB_STOP);         /* asked again by the shell's calls: nothing more */
    for (t = 0; t < 30000 && !rdcu_tb_down_done(); t++) tick();
    CHECK(fig(&f) && f.state == 3 && f.carry, "torn down, what it handed on kept in the image");
    CHECK(said("what it handed on kept"), "logged");
    ticks(100);
    CHECK(fig(&f) && f.state == 3 && f.starts == 1, "nothing made again before the start");
    mark = nlines;
    rdcu_tb_up();
    for (t = 0; t < 20000 && !said("start ended"); t++) tick();
    CHECK(fig(&f) && f.starts == 2 && f.state == 1 && !f.carry && said("its start given what the instance before handed on"),
          "a new handle, its start given the block, which is spent");
    CHECK(said("start ended: 00000000, the software one"), "the new start ended well");
    /* a restart: stopped and torn down, no start follows */
    rdcu_tb_down(RDCU_TB_STOP);
    for (t = 0; t < 30000 && !rdcu_tb_down_done(); t++) tick();
    ticks(200);
    CHECK(fig(&f) && f.state == 3 && f.starts == 2 && heap_live == 0, "a restart's stop: torn down, nothing made again");
}

/* the unload with a handle not torn down */
static void t_shutdown(void)
{
    struct rdcu_tb_fig f;
    cas = "the unload";
    setup(0, FAB_DEV_USB4);
    CHECK(boot(20000) && fig(&f) && f.state == 1, "started");
    cfg[0][4] |= 4;                     /* bus mastering on */
    CHECK(rdcu_tb_shutdown() == 1, "the XMS block to be kept");
    CHECK((get32(0, 0x04) & 4UL) == 0 && (get32(0, 0x04) & 2UL) != 0, "its bus mastering cleared alone");
    CHECK(said("not torn down at the shut down"), "logged");
    /* the model's handle torn down, so that the next case begins clean */
    finish();
}

static void t_firmware(void)
{
    struct rdcu_tb_fig f;
    unsigned long t;
    int early = 0;
    cas = "a firmware start";
    setup(1, 0);
    CHECK(said("host interface at 0a:00.0 (8086:15bf, class 088000"), "Alpine Ridge found");
    CHECK(boot(20000), "the start ended");
    CHECK(said("start ended: 00000000, the firmware's") && fw_ready == 1, "bound: the driver's ready sent");
#ifdef RDCU_TBT_VIEW_VERSION
    CHECK(view_idle() >= 1 && tv[0].tunnel == RDCU_TV_WHOLE &&
          tv[0].flags == ((RDCU_TM_FIRMWARE << RDCU_TNF_MODESHIFT) | RDCU_TNF_ACTIVE), "view: the firmware's connection manager");
#else
    CHECK(view_idle() == 1 && tv[0].tunnel == RDCU_TV_NOTBUILT && tv[0].vendor == 0x8086, "view: the host alone");
#endif
    ticks(600);
    rdcu_tb_down(RDCU_TB_SUSPEND);
    for (t = 0; t < 20000 && !rdcu_tb_down_done(); t++) tick();
    CHECK(fig(&f) && f.state == 2, "suspended");
    rdcu_tb_up();
    for (t = 0; t < 20000 && !(fig(&f) && f.state == 1 && f.owed == 0); t++) tick();
    CHECK(f.state == 1 && fw_ready == 2, "resumed: ready sent again");
    rdcu_tb_down(RDCU_TB_STOP);
    for (t = 0; t < 30000 && !rdcu_tb_down_done(); t++) tick();
    CHECK(fig(&f) && f.state == 3 && dma_live == 0, "stopped and torn down");

    cas = "a resume the firmware does not answer";
    setup(1, 0);
    CHECK(boot(20000), "the start ended");
    ticks(600);
    rdcu_tb_down(RDCU_TB_SUSPEND);
    for (t = 0; t < 20000 && !rdcu_tb_down_done(); t++) tick();
    CHECK(rdcu_tb_up_done(), "no resume owed while suspended");
    g_fake.OnTx = 0;
    rdcu_tb_up();
    for (t = 0; t < 60000 && !(fig(&f) && f.state == 3); t++) {
        if (rdcu_tb_up_done()) early = 1;
        tick();
    }
    CHECK(f.state == 3 && said("resume ended: ") && !early, "a failed resume not counted ended before its teardown");
    CHECK(rdcu_tb_up_done(), "ended once it is torn down");
    g_fake.OnTx = fw_tx;

    cas = "a firmware that does not answer";
    setup(1, 0);
    g_fake.OnTx = 0;
    CHECK(boot(60000), "the start ended");
    CHECK(said("start ended: fffffff3"), "failed");
    for (t = 0; t < 30000 && !(fig(&f) && f.state == 3); t++) tick();
    CHECK(f.state == 3 && said("torn down") && dma_live == 0, "a failed start stopped and torn down");
    CHECK(view() == 1 && tv[0].tunnel == RDCU_TV_NOHANDLE, "view: a host torn down, its node alone");
    CHECK(rdcu_tb_down_done(), "nothing owed to a stop");
    rdcu_tb_up();
    ticks(100);
    CHECK(fig(&f) && f.state == 3 && f.starts == 1, "not made again at a start");
    /* made again at the start after a stop for Windows' start */
    g_fake.OnTx = fw_tx;
    rdcu_tb_down(RDCU_TB_STOP);
    CHECK(rdcu_tb_down_done(), "nothing to stop");
    mark = nlines;
    rdcu_tb_up();
    for (t = 0; t < 20000 && !said("start ended"); t++) tick();
    CHECK(fig(&f) && f.starts == 2 && f.state == 1 && said("start ended: 00000000, the firmware's"),
          "made again at the start after a stop for Windows' start");
    finish();
}

/* an ASM4242's handover (lane D7; record 0034, section 11.5; question 959):
   run on the handle's context before its start is asked, the boot wait
   going on for it; a stop that comes while it runs tears the handle down
   with no start asked, and the start after Windows' start runs it again */
static void t_handover(void)
{
    struct rdcu_tb_fig f;
    unsigned long t;
    cas = "an ASM4242's handover before its start";
    setup(0, 0);
    osc_on = 1;
    osc_runs = osc_owed_at_run = 0;
    budget_us = 100UL;
    rdcu_tb_boot();
    tick();
    CHECK(fig(&f) && f.osc == 1 && f.owed == 0 && f.parked && said("its start held for the ASM4242's handover"),
          "the start held while the handover's call runs, parked on the handle's context");
    CHECK(rdcu_tb_starting(), "the boot wait goes on for the handover");
    for (t = 0; t < 20000 && rdcu_tb_starting(); t++) tick();
    CHECK(!rdcu_tb_starting() && osc_runs == 1 && osc_owed_at_run == 0, "the handover ran once, before any ask");
    CHECK(fig(&f) && f.osc == 0 && f.state == 1 && f.starts == 1 && said("start ended: 00000000, the software one"),
          "then the start asked and ended");
    finish();
    cas = "a stop while the handover runs";
    setup(0, 0);
    osc_runs = osc_owed_at_run = 0;
    budget_us = 100UL;
    rdcu_tb_boot();
    tick();
    CHECK(fig(&f) && f.osc == 1 && f.parked, "the handover's call parked");
    rdcu_tb_down(RDCU_TB_STOP);
    for (t = 0; t < 20000 && !rdcu_tb_down_done(); t++) tick();
    CHECK(rdcu_tb_down_done() && fig(&f) && f.state == 3 && f.osc == 0 && f.owed == 0 && heap_live == 0 &&
          said("stopped before its start was asked: torn down") && !said("start ended"),
          "the handover's call ended, the handle torn down with no start asked");
    CHECK(osc_runs == 1 && osc_owed_at_run == 0, "one handover, before any ask");
    rdcu_tb_up();
    for (t = 0; t < 20000 && !said("start ended"); t++) tick();
    CHECK(fig(&f) && f.state == 1 && f.starts == 2 && osc_runs == 2 && osc_owed_at_run == 0 &&
          said("start ended: 00000000, the software one"),
          "made anew at the start after Windows' start, the handover run again before its start");
    osc_on = 0;
    finish();
}

/* design record 0052, section 4: the NVMe side's survey before the grant; a
   host interface above a kept port gets no handle, as /NOTB leaves one */
static unsigned sv_calls, sv_np;
static int sv_whole;
static unsigned sv_survey(const unsigned long *locs, unsigned n, unsigned long *ports, unsigned np, int whole)
{
    (void)locs;
    (void)n;
    (void)ports;
    sv_whole = whole;
    sv_calls++;
    sv_np = np;
    return 0;
}
static int sv_cm_off(unsigned long loc)
{
    (void)loc;
    return 1;
}
static const struct rdcu_nv_side sv_side = { sv_survey, sv_cm_off, 0, 0, 0, 0, 0, 0 };

static void t_nvme_survey(void)
{
    struct rdcu_tb_fig f;
    cas = "the NVMe survey before the grant";
    rdcu_nv_side = &sv_side;
    sv_calls = 0;
    setup_options(1, 0, 0, 1);
    rdcu_nv_side = 0;
    CHECK(sv_calls == 1 && sv_np == 1 && sv_whole, "the survey given the one port before its grant");
    CHECK(said("0 port(s) granted to the hot plug") && !rdcu_hp_wanted(), "the port it kept out not granted");
    CHECK(said("no handle for the run: held back by the NVMe survey") && rdcu_tb_figures(0, &f) == 0,
          "the host interface above it given no handle");
    CHECK(boot(20000) && !fig(&f), "nothing made");
    rdcu_nv_side = &sv_side;
    scan_missed = 1;
    setup_options(1, 0, 0, 1);
    scan_missed = 0;
    CHECK(sv_calls == 2 && !sv_whole, "a function past the scan's: the survey told its lists are not whole");
    {
        unsigned long l[18];
        unsigned i;
        l[0] = LOC_A;
        for (i = 1; i < 18; i++) l[i] = LOC_P;      /* the hot plug port, seventeen times */
        rdcu_tb_scan(l, 18, 0);
    }
    CHECK(sv_calls == 3 && sv_np == 16 && !sv_whole, "seventeen ports: the same");
    rdcu_nv_side = 0;
}

int main(void)
{
    setvbuf(stdout, 0, _IONBF, 0);
    cas = "the actions' default";
    CHECK(rdcu_tb_act == rdcu_hp_act, "the actions given to the hot plug's side by default (lane D4)");
    t_scan();
    t_software();
    t_notbpcie();
    t_notbusb();
    t_gate();
    t_poll_parked();
    t_suspend_then_stop();
    t_suspend_again();
    t_stop_parked();
    t_handover_names();
    t_carry();
    t_shutdown();
    t_firmware();
    t_handover();
    CHECK(heap_live == 0, "nothing of the heap left at the end");
    CHECK(seam_hp_calls == 0, "the seam's side of the hot plug never called with no port granted");
    t_hotplug_switches();
    t_nvme_survey();
    CHECK(heap_live == 0, "nothing of the heap left after the switch cases");
    printf("tbmodel: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
