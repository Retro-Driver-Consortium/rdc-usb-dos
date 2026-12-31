/* ctlink.c - the DOS host's contract units linked with rdc-usb-core's
   contract build (design record 0002, section 4.47): src/common, the UHCI,
   OHCI and EHCI cores and the interim xHCI core, each compiled with
   RDCU_ON_CONTRACT, with src/dos/rdcusvc.c, rdcuhcc.c and rdcuos.c.

   Written new in rdc-usb-dos; test code, not a driver of this project. Built
   for the build host with Open Watcom 2, and with GCC, and run by
   scripts\build.ps1 -Target src; a failure stops the build. That it links is
   the check that every service the cores call is this host's; it then
   checks the image's list of cores (RdcuCoreList: one table of each class,
   each of the contract's version, the list ended) and makes and frees one
   controller of each class through the front, which calls the cores' own
   create and destroy over this host's memory, no register touched; and,
   between them, each core's answer to a move of its delivery to polling
   before its start (busy), with stage 4's host side over it; and it
   runs the core's own pool, twelve pages taken by HsDmaAlloc and given back
   by UsbDmaRelease, the entry RdcuCtlRelease calls, four cycles, the pool as
   it was (section 4.47).

   And the class side (section 4.47.3): rdc-usb-function-drivers' units the image
   links on the contract (the adapter's contract form, the seam host's twin,
   the class binding, the class helpers, the HID glue and core, the storage
   glue, its services, the slot layer and the unit core, the card watch, the
   SCSI commands), each compiled with RDCU_ON_CONTRACT and given on the
   command line, with rdcuclb.c built in: that it links is the check that
   every service and entry they call is the core's or this host's (the slot
   layer's hooks rdcuclb.c's own), with the DOS disk watch and block layer
   receiving the storage slots, and the HID side's two upcalls stood in for;
   then that rdcuclb.c gives
   rdcusvc.c's upcalls the binding's and the adapter's entries, no
   refunction, the twin's settings read through rdcuos.c's answer to a name
   and the class log's level this host's, and that the two glues' rows are
   registered.

   And the stalls of rdc-usb-core's src/xhci (design record 0037, gap L): on
   an xHCI made by its core, its registers a model in memory, the BIOS
   hand-back and the halt, every stall counted: each ends within its bound
   when a register never settles, and the hand-back held to just inside
   every bound completes with its stall the sum, 3,001 ms at most.

   rdcucpu.h's ports are inline instructions, so this file stands in for it,
   as ctmodel.c does; the platform's other functions are stubs that the
   create and the destroy do not reach but for the log. */
#include <stdio.h>
#include <string.h>
#define RDCUCPU_H
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned long u32;
typedef unsigned long long u64;
typedef signed char s8;
typedef signed short s16;
typedef signed long s32;
typedef signed long long s64;
#ifndef NULL
#define NULL ((void *)0)
#endif
#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))
u8 inb(u16 port) { (void)port; return 0xFF; }
u16 inw(u16 port) { (void)port; return 0xFFFF; }
u32 inl(u16 port) { (void)port; return 0xFFFFFFFFUL; }
void outb(u16 port, u8 v) { (void)port; (void)v; }
void outw(u16 port, u16 v) { (void)port; (void)v; }
void outl(u16 port, u32 v) { (void)port; (void)v; }

#include "rdcuhost.h"
#include "rdcucore.h"
#include "usbnt.h"     /* the core's own DMA pool: HsDmaAlloc and UsbDmaRelease,
                          the entries RdcuCtlStart and RdcuCtlRelease use */
#include "rdcutest.h"
#include "rdcuirq.h"
static unsigned model_measure_probe, model_turn, model_longest_turn, model_full_config_allocs;

#define rdcu_big_alloc ModelBigAlloc
#include "rdcuos.c"
#undef rdcu_big_alloc
/* The adapter's own heap blocks (RdcuSvcMemAlloc) count as well as the
   class blocks: a configuration-sized one during a measured probe fails. */
void *ModelSvcHeapAlloc(u32 size)
{
    if (model_measure_probe && size >= 60000) model_full_config_allocs++;
    return rdcu_heap_alloc(size);
}
#define rdcu_heap_alloc ModelSvcHeapAlloc
#include "rdcusvc.c"
#undef rdcu_heap_alloc

void *rdcu_big_alloc(u32 size)
{
    /* A USB configuration length is 16-bit. The 64 KiB command buffer
       is a separate, expected allocation at bind time. */
    if (model_measure_probe && size >= 60000 && size < 65536UL) model_full_config_allocs++;
    return ModelBigAlloc(size);
}

void ModelProbeVisits(unsigned count)
{
    if (!model_measure_probe) return;
    model_turn += count;
    if (model_turn > model_longest_turn) model_longest_turn = model_turn;
}
#include "rdcutsv.c"
#include "ctxchg.h"
#include "rdcuhcc.c"
#include "rdcuclb.c"

u32 rdcu_ser_bdf(const RDCU_HOST *host) { return host->bdf; }

#if RDCU_API_V09
int rdcu_hid_registered(void) { return 1; }

/* This fixture has no DOS device inventory. */
u16 rdcu_ser_tree_id(const RDCU_HOST *host, const RDCU_DEV *dev)
{
    (void)host;
    (void)dev;
    return 0;
}

/* This fixture has no DOS storage inventory. */
int rdcu_api_xfer_storage(u32 id, RDCU_DEV *dev)
{
    (void)id;
    (void)dev;
    return 0;
}
#endif
#include "rdcuhdsg.h"
#include "xhci_xfer.h"
#include "xhci_adapt.h"  /* the xHCI adapter's handle, for the stalls' bounds (design record 0037, gap L) */
extern const RDCUCL_CB_ROW MscRow;     /* rdcumssg.c (rdcumssn.h, which beside usbnt.h is not included) */

/* The DOS disk watch and block layer see the real UAS slots. */
#include "rdcustor.c"
#define default_bpb model_block_default_bpb
#include "rdcublk.c"
#undef default_bpb

/* no places: a stopped device is kept by none (rdcustop.c, under test in stoplistmodel.c) */
int rdcu_slot_place(int slot, u32 *port, u32 *route) { (void)slot; (void)port; (void)route; return 0; }
void rdcu_cd_watch(void) {}
void rdcu_cd_figures(const char *when) { (void)when; }
void rdcu_cd_summary(void (*say)(const char *, ...)) { (void)say; }
void rdcu_usb_pass(void) {}
u32 rdcu_stop_fenced(void) { return 0; }
u32 rdcu_dev_gen(u32 dev) { (void)dev; return 0; }
int rdcu_hc_runs(u32 bdf) { (void)bdf; return 0; }
u32 rdcu_dev_bdf(u32 id) { (void)id; return 0; }
int rdcu_wb_same_place(u32 k, u32 dev) { (void)k; (void)dev; return 0; }      /* rdcuwbc.c's: no take-back here */
void *plat_rm(u32 segoff) { (void)segoff; return NULL; }
int plat_lost_say(int letter) { (void)letter; return 1; }

/* The HID core's two calls up and the device summary line. */
void OsKbdInput(const USB_KEY_EVENT *Events, ULONG Count) { (void)Events; (void)Count; }
void OsMouseInput(const USB_MOUSE_EVENT *Event) { (void)Event; }
void rdcu_usb_dev_said(const struct RdcuHost *h, RDCU_DEV *dev) { (void)h; (void)dev; }
/* rdcuirq.c, which rdcuos.c's answer to RdcUsbUseInterrupts reads: no line built */
struct rdcu_irq_state rdcu_irq;
u32 rdcu_irq_built(const struct rdcu_irq_state *st) { (void)st; return 0; }
/* The model starts the controllers in polling mode with no shared IRQ owners. */
u32 rdcu_irq_start_gate(const struct rdcu_irq_state *st, u32 line, u32 bdf)
{ (void)st; (void)line; (void)bdf; return 0; }
u32 rdcu_irq_start_line(const struct rdcu_irq_state *st, u32 line, u32 bdf)
{ (void)st; (void)line; (void)bdf; return 0; }
u32 rdcu_irq_shared_slot(const struct rdcu_irq_state *st, u32 line, u32 bdf)
{
    (void)st; (void)line; (void)bdf;
    return 0;
}

/* rdcutsv.c's rdcuplt.h (design record 0034, section 11.2; question 919):
   the image's one set of services, linked with rdc-usb-core's src/usb4 as
   well, is the check that every service the controllers' cores and the
   Thunderbolt handles' units call is defined once */
static int plt_heap;
void *rdcu_plt_alloc(unsigned long size) { plt_heap++; return rdcu_heap_alloc((u32)size); }
void rdcu_plt_free(void *p) { plt_heap--; rdcu_heap_free(p); }
void *rdcu_plt_dma_alloc(unsigned long size, unsigned long align, unsigned long *phys)
{
    u32 ph = 0;
    void *p = rdcu_dma_take((u32)size, (u32)align, &ph);
    *phys = ph;
    return p;
}
void rdcu_plt_dma_free(void *p, unsigned long size) { rdcu_dma_give(p, (u32)size); }
void rdcu_plt_dma_keep(void) {}
unsigned long rdcu_plt_ms(void) { return rdcu_ms(); }
unsigned long rdcu_plt_ticks(void) { return rdcu_ticks(); }
unsigned long rdcu_plt_khz(void) { return 1000; }
void rdcu_plt_stall(unsigned long us) { (void)us; }
int rdcu_plt_log(const char *line) { (void)line; return 1; }
unsigned long rdcu_plt_cfg_read(unsigned long loc, unsigned long off, unsigned long len)
{
    (void)loc; (void)off; (void)len;
    return 0xFFFFFFFFUL;
}
void rdcu_plt_cfg_write(unsigned long loc, unsigned long off, unsigned long len, unsigned long val)
{
    (void)loc; (void)off; (void)len; (void)val;
}
unsigned long rdcu_plt_pci_last(void) { return 0; }
void rdcu_plt_pci_raise(unsigned long bus) { (void)bus; }
volatile void *rdcu_plt_map(unsigned long phys, unsigned long len) { (void)phys; (void)len; return 0; }
unsigned long rdcu_plt_rd32(volatile void *base, unsigned long off) { (void)base; (void)off; return 0xFFFFFFFFUL; }
void rdcu_plt_wr32(volatile void *base, unsigned long off, unsigned long val) { (void)base; (void)off; (void)val; }
void rdcu_plt_deferred(void) {}
int rdcu_plt_budget_spent(void) { return 0; }
void rdcu_plt_budget_start(void) {}
struct rdcu_ctx *rdcu_ctx_current(void) { return 0; }
int rdcu_ctx_park(unsigned long not_before) { (void)not_before; return 0; }

u32 rdcu_opts, rdcu_own, rdcu_have_tsc = 1, rdcu_mode;
volatile u32 rdcu_work_wake;
static u32 now_ms, lines;
u32 rdcu_ms(void) { return now_ms++; }
u32 rdcu_ticks(void) { return now_ms; }
u32 rdcu_khz(void) { return 1000; }
/* the stalls (design record 0037, gap L): every RdcuSvcStall of the cores is
   rdcusvc.c's rdcu_udelay, counted here; a register model the stalls step
   (stall_step) changes the registers at set times, and past a minute of
   stalls every register reads all ones, the controller gone, so that a wait
   with no bound ends the case instead of the test */
static u32 stalled_us;
static void (*stall_step)(void);
static volatile u32 *stall_regs;
void rdcu_udelay(u32 us)
{
    u32 i;
    stalled_us += us;
    if (stall_step != NULL) stall_step();
    if (stall_regs != NULL && stalled_us > 60000000UL)
        for (i = 0; i < 1024; i++) stall_regs[i] = 0xFFFFFFFFUL;
}
static char model_rw_log[256];
void rdcu_log(const char *s)
{
    if (strstr(s, "sense ") != NULL)
        snprintf(model_rw_log, sizeof(model_rw_log), "%s", s);
    lines++;
}
static void (*model_log_line)(const char *);
u32 rdcu_log_line(const char *s)
{
    if (model_log_line != NULL) model_log_line(s);
    lines++;
    return 1;
}
void rdcu_logu(u32 v) { (void)v; }
void rdcu_logx(u32 v) { (void)v; }
int rdcu_on_work_stack(void) { return 1; }
static int model_parkable, model_timed_poll;
static unsigned model_parks;
int rdcu_budget_spent(void)
{
    /* On the PIT path the allowance is already spent at each probe check. */
    ModelProbeVisits(16);
    return model_parkable;
}
static void ModelPoll(void);
static void (*model_park_hook)(void);
void rdcu_inline_poll(void) { ModelPoll(); }
void rdcu_park(u32 not_before, void *ev)
{
    (void)ev;
    if (model_parkable) {
        model_parks++;
        model_turn = 0;
        if (model_park_hook != NULL) model_park_hook();
        ModelPoll();
        if (!model_timed_poll && (s32)(not_before - now_ms) > 0) now_ms = not_before;
    }
}
void *plat_mmio(u32 phys, u32 len) { (void)phys; (void)len; return NULL; }
u32 rdcu_hc_leave(u32 opts) { return opts & 15; }
u32 rdcu_hc_left(u32 leave, u32 type) { return (leave >> (type >> 4)) & 1; }

/* a pool of 3,072 KB, below the default since design record 0042 (rdcudos.asm's CORE_POOL), whose two fifths, the heap, hold
   rdc-usb-core's XHCI_CORE of 289,400 bytes beside the other cores' state (design record
   0037, gap H and step 3) */
#define CT_POOL (768UL * 4096)
#ifndef RDCU_POOL_MAX_KB
#error the build gives the pool's most in KB (rdcuinit.inc, RDCU_POOL_MAX)
#endif
#define CT_UAS_POOL_MAX ((u32)RDCU_POOL_MAX_KB * 1024UL)
static u8 pool[CT_UAS_POOL_MAX + 4096];
static int fails, checks;

static void check(int ok, const char *what, u32 v)
{
    checks++;
    if (!ok) {
        fails++;
        printf("FAIL %s (%lx)\n", what, (unsigned long)v);
    }
}

/* The core's own pool through the host's DMA service (design record 0002,
   section 4.47): twelve pages taken by HsDmaAlloc, as the core's start takes
   them, and given back by UsbDmaRelease, the entry RdcuCtlRelease calls, one
   page at a time; four cycles, the pool as it was. The handle is cast to the
   core's own type, which only this test does. */
static void core_cycles(RDCU_CTL *ctl)
{
    USB_HC *hc = (USB_HC *)(void *)ctl;
    void *pg[12];
    u32 first[12], base, k, j, ok, same;
    ULONG phys;

    base = rdcu_os.dma_used;
    for (k = 0; k < 4; k++) {
        ok = same = 1;
        for (j = 0; j < 12; j++) {
            pg[j] = HsDmaAlloc(hc, 4096, &phys);
            if (pg[j] == NULL || (phys & 4095) != 0) ok = 0;
            if (k == 0) first[j] = (u32)pg[j];
            else if ((u32)pg[j] != first[j]) same = 0;
        }
        check(ok, "twelve pages of the core's pool", k);
        check(rdcu_os.dma_used == base + 12, "the twelve counted in use", rdcu_os.dma_used - base);
        if (k > 0) check(same, "the same twelve pages, every cycle", k);
        UsbDmaRelease(hc);
        check(rdcu_os.dma_used == base, "every page given back by the release", rdcu_os.dma_used - base);
    }
}

/* The register model of the stalls' cases: one page, the operational
   registers at 20h, the USB Legacy Support capability at 400h. */
#define ST_OP       0x20UL
#define ST_LEG      0x400UL
static u32 st_regs[1024 + 1];
static volatile u32 *st_r;
static u32 st_t_cnr, st_t_rst, st_phase;
#define ST_REG(off) st_r[(off) / 4]

/* the hand-back with every transition held to just inside its bound
   (rdc-usb-core's xhci_adapt.c, XHCI_ADAPT_RESET_MS, 1,000 ms each): CNR
   clears after 999 ms; HCRST, once written, clears 999 ms after the 1 ms that
   follows it, CNR then set again and clear 999 ms later */
static void st_hold(void)
{
    if (st_phase == 0 && stalled_us - st_t_cnr >= 999000UL) {
        ST_REG(ST_OP + XHCI_OP_USBSTS) &= ~XHCI_USBSTS_CNR;
        st_phase = 1;
    } else if (st_phase == 1 && (ST_REG(ST_OP + XHCI_OP_USBCMD) & XHCI_USBCMD_HCRST) != 0) {
        st_t_rst = stalled_us;
        st_phase = 2;
    } else if (st_phase == 2 && stalled_us - st_t_rst >= 999000UL) {
        ST_REG(ST_OP + XHCI_OP_USBCMD) &= ~XHCI_USBCMD_HCRST;
        ST_REG(ST_OP + XHCI_OP_USBSTS) |= XHCI_USBSTS_CNR;
        st_t_cnr = stalled_us;
        st_phase = 3;
    } else if (st_phase == 3 && stalled_us - st_t_cnr >= 999000UL) {
        ST_REG(ST_OP + XHCI_OP_USBSTS) &= ~XHCI_USBSTS_CNR;
        st_phase = 4;
    }
}

/* The stalls of rdc-usb-core's src/xhci that this host's calls reach with
   interrupts off and cannot park (design record 0037, gap L): the hand-back
   to the BIOS, three waits of 1,000 ms and 1 ms, 3,001 ms in all, and the
   halt, 32 ms, each run on a controller made by its core, its registers this
   model, and held to its bound: a register that never settles ends the wait
   at its first time-out, and one held to just inside every bound meets the
   sum and completes. */
static void stalls(void)
{
    struct RdcuHost *h = &rdcu_hcc[3];
    PXHCI_ADAPT_CTL obj;
    RDCU_U32 out;
    RDCU_STATUS st;
    RDCU_BOOL halted;

    memset(h, 0, sizeof(*h));
    h->magic = RDCU_HCC_MAGIC;
    h->id.Vendor = 0x8086;
    h->id.Device = 0x1003;
    h->id.Class = RDCU_PCI_CLASS_XHCI;
    if (RdcuCtlCreate(h, &h->id, &h->ctl) != RDCU_OK || h->ctl == NULL) {
        check(0, "an xHCI made for the stalls", 0);
        return;
    }
    obj = (PXHCI_ADAPT_CTL)(void *)h->ctl;
    st_r = (volatile u32 *)(((u32)st_regs + 3) & ~3UL);
    stall_regs = st_r;
    /* Enter the real start policy without bringing up a hardware model. */
    {
        RDCU_START start = {0};
        RDCU_STARTED started = {0};
        RDCU_SETTING settings[RDCU_SET_COUNT] = {{0}};
        u32 i;

        start.Size = sizeof(start);
        start.Version = RDCU_CONTRACT_VERSION;
        start.SettingsVersion = RDCU_SET_TABLE_VERSION;
        start.Id = h->id;
        start.Settings = settings;
        start.SettingCount = RDCU_SET_COUNT;
        for (i = 0; i < RDCU_SET_COUNT; i++) settings[i].Id = i;
        start.Windows[0].Kind = RDCU_WINDOW_MEMORY;
        start.Windows[0].Base = (void *)st_r;
        start.Windows[0].Length = 1;
        st = RdcuCtlStart(h->ctl, &start, &started);
        check(st == RDCU_E_FAILED && obj->RootPortsAtStart,
              "DOS xHCI start selects root enumeration before window refusal", st);
        check(obj->RemovalNotSignalled && obj->Core->GoneTicketPoll,
              "DOS xHCI start enables Gone-port ticket polling", obj->Core->GoneTicketPoll);
        check(XhciImodIntervalChoose(obj->Core->Hc.ImodStatus,
                                    obj->Core->Hc.ImodRequested) == 4000,
              "DOS xHCI start chooses a one-millisecond moderation interval",
              obj->Core->Hc.ImodRequested);
        RdcuCtlRelease(h->ctl);
    }
    obj->Core->Hc.ResourceBase = (ULONG_PTR)st_r;
    obj->BiosCap = ST_LEG;
    obj->BiosOpOffset = ST_OP;

    /* the hand-back, CNR never clear: the first wait's 1,000 ms, then late */
    memset((void *)st_r, 0, 4096);
    ST_REG(ST_OP + XHCI_OP_USBSTS) = XHCI_USBSTS_HCH | XHCI_USBSTS_CNR;
    obj->BiosOwed = 1;
    stalled_us = 0;
    st = RdcuCtlBiosReturn(h->ctl, &out);
    check(st == RDCU_E_TIMEOUT && out == RDCU_BIOS_RESET_FAILED, "a hand-back whose CNR never clears: late", st);
    /* the model's PCI bus holds no device: the fence after it looks twice, 2 ms apart (design record 0064) */
    check(stalled_us <= 1002000UL, "its stall within its first wait's 1,000 ms", stalled_us);

    /* the hand-back, HCRST never clear: 1 ms and the second wait's 1,000 ms */
    memset((void *)st_r, 0, 4096);
    ST_REG(ST_OP + XHCI_OP_USBSTS) = XHCI_USBSTS_HCH;
    obj->BiosOwed = 1;
    stalled_us = 0;
    st = RdcuCtlBiosReturn(h->ctl, &out);
    check(st == RDCU_E_TIMEOUT && out == RDCU_BIOS_RESET_FAILED, "a hand-back whose HCRST never clears: late", st);
    check(stalled_us <= 1003000UL, "its stall within 1 ms and the second wait's 1,000 ms", stalled_us);

    /* the hand-back held to just inside every bound: it completes, its stall
       the sum, 3,001 ms at most */
    memset((void *)st_r, 0, 4096);
    ST_REG(ST_OP + XHCI_OP_USBSTS) = XHCI_USBSTS_HCH | XHCI_USBSTS_CNR;
    ST_REG(ST_LEG) = 0x01000001UL;
    obj->BiosOwed = 1;
    stalled_us = 0;
    st_t_cnr = 0;
    st_phase = 0;
    stall_step = st_hold;
    st = RdcuCtlBiosReturn(h->ctl, &out);
    stall_step = NULL;
    check(st == RDCU_OK && out == RDCU_BIOS_SILENT && st_phase == 4,
          "a hand-back held to just inside every bound completes", st);
    check(stalled_us >= 2998000UL && stalled_us <= 3001000UL,
          "its stall the sum of its bounds, 3,001 ms at most", stalled_us);
    check((ST_REG(ST_LEG) & 0x01000000UL) == 0, "the OS's ownership given up", ST_REG(ST_LEG));

    /* the halt, HCH never set: 32 ms, then the memory kept */
    memset((void *)st_r, 0, 4096);
    obj->Core->Hc.HcInfo.OperationalOffset = ST_OP;
    obj->Mapped = 1;
    stalled_us = 0;
    halted = RdcuCtlHalt(h->ctl);
    check(!halted && obj->HaltKept, "a halt never seen: not proven, the memory kept", halted);
    check(stalled_us <= 32000UL, "its stall within 32 ms", stalled_us);
    obj->Mapped = 0;
    stall_regs = NULL;
    rdcu_hcc_n = 0;
}

#include "uasmodel.h"

#include "rdcuauen.h"

#define CT_RING_MAGIC 0x47524452UL  /* rdcuapi.h, RDCU_RING_MAGIC */

static struct winring sound_ring;
static u8 sound_output[64];

static struct winring *sound_map(u32 at)
{
    return at == 1 ? &sound_ring : NULL;
}

static int sound_start(struct adev *a, int dir)
{
    (void)a;
    (void)dir;
    return 0;
}

static void sound_stop(struct adev *a, int dir)
{
    (void)a;
    (void)dir;
}

static u32 sound_pos(struct adev *a, int dir)
{
    (void)a;
    (void)dir;
    return 0;
}

static void sound_worker(void)
{
    static const struct aehost host = {
        NULL, sound_map, NULL, 400, 40, 120, 15, 0, CT_RING_MAGIC
    };
    static struct adevops ops;
    static struct adev dev;
    u32 id = 0;
    int n;
    ops.start = sound_start;
    ops.stop = sound_stop;
    ops.pos = sound_pos;
    dev.ops = &ops;
    dev.caps = WINAC_OUT;
    dev.out.present = 1;
    dev.out.rate = 48000;
    dev.out.buf = sound_output;
    dev.out.size = sizeof(sound_output);
    dev.out.period = 16;
    aeng_init(&host);
    n = adev_register(&dev);
    check(n >= 0, "sound worker registers a device", n);
    sound_ring.magic = WINRING_MAGIC;
    sound_ring.size = 64;
    check(aeng_open(n, 0, 1, 48000, 16, 2, 0, &id) == WINE_BADFN,
          "sound worker refuses the other ring magic", id);
    sound_ring.magic = CT_RING_MAGIC;
    sound_ring.size = 63;
    check(aeng_open(n, 0, 1, 48000, 16, 2, 0, &id) == WINE_BADFN,
          "sound worker refuses a partial frame", id);
    sound_ring.size = 64;
    check(aeng_open(n, 0, 1, 48000, 16, 2, 0, &id) == WINE_OK && id == 1,
          "sound worker opens the caller ring", id);
    aeng_poll();
    /* The engine at the pin marks the ring at a removal and answers AC_START
       for the removed device's stream with WINE_NODEV until it is closed. */
    sound_ring.flags = 0;
    adev_unregister(&dev);
    check((sound_ring.flags & RF_GONE) != 0, "sound worker removal marks the ring gone", sound_ring.flags);
    check(aeng_ctl(id, AC_START, 0) == WINE_NODEV, "engine refuses START after removal", id);
    check(adev_register(&dev) == n, "sound worker device returns under its number", n);
    check(aeng_ctl(id, AC_CLOSE, 0) == WINE_OK, "sound worker closes the stream", id);
    aeng_shutdown();
    check(adev_get(n) == NULL, "sound worker shuts down the engine", n);
}

/* At one packet per millisecond, 100 requests of ten packets occupy
   one second. A nonmultiple of eight exposes the unblocked tail. */
static void iso_interrupts(void)
{
    struct {
        USBPORT_ISO_TRANSFER transfer;
        USBPORT_ISO_PACKET more[9];
    } iso;
    XHCI_TRB trb[10];
    XHCI_ISO_REQUEST req;
    XHCI_ISO_LAYOUT layout;
    USBPORT_ISO_PACKET *packets;
    ULONG i, events = 0, interrupts = 0, status;

    memset(&iso, 0, sizeof(iso));
    memset(&req, 0, sizeof(req));
    memset(&layout, 0, sizeof(layout));
    iso.transfer.Signature = USBPORT_ISO_SIGNATURE;
    iso.transfer.NumberOfPackets = 10;
    packets = iso.transfer.Packet;
    for (i = 0; i < 10; i++) {
        packets[i].FrameNumber = 100 + i;
        packets[i].Length = packets[i].Fragment0Length = 192;
        packets[i].FragmentCount = 1;
        packets[i].Fragment0AddressLo = 0x100000UL + i * 192;
    }
    req.Iso = &iso.transfer;
    req.MaxPacketSize = req.MaxEsitPayload = 192;
    req.PacketsPerFrame = 1;
    req.TdSizeForm = XHCI_TD_SIZE_FORM_PACKETS;
    req.BeiInterval = 8;
    status = XhciXferBuildIso(&req, 0, trb, 10, &layout);
    check(status == XHCI_XFER_OK && layout.TrbCount == 10,
          "one isochronous TRB per packet", status);
    if (status != XHCI_XFER_OK || layout.TrbCount != 10) return;
    for (i = 0; i < 10; i++) {
        if (trb[i].Control & XHCI_TRB_IOC) {
            events++;
            if (!(trb[i].Control & XHCI_TRB_BEI)) interrupts++;
        }
        check(!!(trb[i].Control & XHCI_TRB_BEI) == (i != 7 && i != 9),
              "interrupt unblocked at packet eight and at the tail", i + 1);
    }
    check(events * 100 == 1000 && interrupts * 100 == 200,
          "isochronous interrupt opportunities per second", interrupts * 100);
}

int main(void)
{
    static const u32 cls[4] = { RDCU_PCI_CLASS_UHCI, RDCU_PCI_CLASS_OHCI, RDCU_PCI_CLASS_EHCI, RDCU_PCI_CLASS_XHCI };
    u32 i, used0;
    iso_interrupts();
    rdcu_os_init(((u32)pool + 4095) & ~4095UL, 0x100000UL, CT_POOL, 0);
    check(RdcuCoreVersion() == RDCU_CONTRACT_VERSION, "the cores' contract version", RdcuCoreVersion());
    for (i = 0; i < 4; i++) {
        check(RdcuCoreList[i] != NULL && RdcuCoreList[i]->Class == cls[i] &&
              RdcuCoreList[i]->Version == RDCU_CONTRACT_VERSION, "a table of each class, at the contract's version", i);
    }
    check(RdcuCoreList[4] == NULL, "the list ended", 0);
    used0 = rdcu_os.heap_used;
    for (i = 0; i < 4; i++) {
        struct RdcuHost *h = &rdcu_hcc[i];
        memset(h, 0, sizeof(*h));
        h->magic = RDCU_HCC_MAGIC;
        h->id.Vendor = 0x8086;
        h->id.Device = 0x1000 + i;
        h->id.Class = cls[i];
        check(RdcuCtlCreate(h, &h->id, &h->ctl) == RDCU_OK && h->ctl != NULL, "a controller made by its core", i);
        /* stage 4's moves (record 0002, section 4.47, questions 893 and 895) on a
           controller made and not started: the core's answer, busy, and the
           host's own refusal of a switch on of one started polled */
        h->state = HCC_STARTED;
        h->irq_mode = RDCU_IRQ_NONE;
        rdcu_hcc_n = i + 1;
        check(h->ctl != NULL && RdcuCtlDelivery(h->ctl, RDCU_IRQ_NONE) == RDCU_E_BUSY && rdcu_hcc_irq_off(i) == RDCU_E_BUSY &&
              !h->live, "a move to polling of one not started: busy", i);
        check(rdcu_hcc_irq_on(i) == RDCU_E_PARAM, "a switch on of one started polled refused", i);
        h->state = HCC_FREED;
        if (h->ctl != NULL) {
            if (i == 0) core_cycles(h->ctl);
            RdcuCtlDestroy(h->ctl);
        }
        h->ctl = NULL;
    }
    check(rdcu_os.heap_used == used0, "every block given back at the destroy", rdcu_os.heap_used - used0);
    {
        RDCU_PCI_ID id;
        RDCU_CTL *c = (RDCU_CTL *)&id;
        memset(&id, 0, sizeof(id));
        id.Class = 0x000C0340UL;
        check(RdcuCtlCreate(&rdcu_hcc[0], &id, &c) == RDCU_E_NOT_SUPPLIED && c == NULL, "no core of the class", 0);
    }
    {
        /* question 919: the connection manager's adapter made and freed on a
           Thunderbolt handle through the image's one set of services */
        static RDCU_TSV_HOST t;
        RDCU_TBT *tbt = RDCU_NULL;
        RDCU_TBT_NEEDS needs;
        used0 = rdcu_os.heap_used;
        rdcu_tsv_init(RDCU_TSV_H(&t), RDCU_TSV_CM, 0x0100UL, 0);
        check(RdcuTbtCreate(RDCU_TSV_H(&t), &tbt, &needs) == RDCU_OK && tbt != RDCU_NULL && needs.WorkStackBytes != 0,
              "a connection manager's state made on a Thunderbolt handle", 0);
        check(rdcu_os.heap_used > used0 && plt_heap == 0, "its memory the image's one RdcuSvcMemAlloc's", rdcu_os.heap_used);
        check(tbt != RDCU_NULL && RdcuTbtDestroy(tbt) == RDCU_OK && rdcu_os.heap_used == used0,
              "and freed, every block given back", rdcu_os.heap_used - used0);
    }
    {
        /* the class side bound (record 0002, section 4.47.3) */
        rdcu_log_level = 3;
        rdcu_cls_bind();
        check(rdcu_hcc_bind != RDCU_NULL && rdcu_hcc_bind->present == RdcuClCbPresentReport &&
              rdcu_hcc_bind->absent == RdcuClCbAbsent && rdcu_hcc_bind->absent_done == RdcuClCbAbsentDone &&
              rdcu_hcc_bind->refunction == RDCU_NULL, "the binding's present and absence, no refunction", 0);
        check(rdcu_hcc_bind != RDCU_NULL && rdcu_hcc_bind->reset_begin == RdcuClAcResetBegin &&
              rdcu_hcc_bind->reset_restore == RdcuClAcResetRestore && rdcu_hcc_bind->reset_end == RdcuClAcResetEnd &&
              rdcu_hcc_bind->xfer_kept == RdcuClAcXferKept, "the reset's upcalls and a kept transfer the adapter's", 0);
        check(rdcu_hcc_bind != RDCU_NULL && rdcu_hcc_bind->service == RdcuClCbService &&
              rdcu_hcc_bind->tick == RdcuClCbTick, "the rows' service and tick", 0);
        check(RdcuClUtLevel == 3, "the class log's level this host's", RdcuClUtLevel);
        check(RdcuClChSetting("RdcUsbMaxPciBus", 77) == 0 && RdcuClChSetting("RdcUsbStorageMaxDisks", 5) == 5,
              "the twin's settings through rdcuos.c's answer to a name, else the default", 0);
        check(RdcuClCbRegister(&MscRow) == RDCUCL_OK && RdcuClCbRegister(&HidRow) == RDCUCL_OK,
              "the storage and HID glues' rows registered", 0);
        rdcu_hcc_bind = RDCU_NULL;
    }
    stalls();
    TestUas();
    sound_worker();
    printf("ctlink: %d checks, %d failures\n", checks, fails);
    return fails != 0;
}
