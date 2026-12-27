/* svcfab.c - rdc-usb-core's connection manager's adapter (src/usb4/rdcutbt.c
   with its tier A) run over this host's services, src/dos/rdcutsv.c, on its
   own work context, src/dos/rdcuctx.c, against rdc-usb-core's fake fabric
   (tests/xhci98/u4_fakefab.c): a start, polls and a stop (design record
   0034, section 11, lane D2; questions 819, 821 and 873 to 880).

   Written new in rdc-usb-dos; test code, not a driver of this project. Built
   for the build host with rdc-usb-core's src/include, src/usb4 and
   tests/xhci98 on the include path and not src/dos, and linked with
   rdcuswt.asm assembled for the build host. The test stands for the DOS host
   twice: as rdcuplt.h (the fabric's registers behind the register window,
   its clock moved by the stalls and by the time a parked call waits, its
   memory as the DMA pages, the host interface's configuration space), and as
   the timer entry that lane D3 writes, calling RdcuTbtWork on the handle's
   context once a timer call, each call with a budget of BUDGET_US, and
   resuming a parked call when its wait is due or the handle is woken. A
   failed check prints FAILED and the run exits 1. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../src/dos/rdcutsv.h"
#include "u4_fakefab.h"

#if !defined(__WATCOMC__) && !defined(__cdecl)
#define __cdecl
#endif

static int fails, checks;
static const char *cas = "";
#define CHECK(c, what) do { checks++; if (!(c)) { fails++; printf("FAILED %s: %s (line %d)\n", cas, what, __LINE__); } } while (0)

#define BUDGET_US   2000UL              /* rdcuusb.c's WORK_BUDGET_MS */
#define BUDGET_LOW  100UL               /* a call's budget spent by the stalls before its sleep */
#define TICK_US     1000UL              /* a timer call a millisecond */

void __cdecl rdcu_work_body(void);
void __cdecl rdcu_work_body(void)
{
    printf("FAILED: the seam worker's body entered\n");
    exit(1);
}

/* ---- rdcuplt.h over the fabric ---- */

static FAB F;
static unsigned char Bar[16];           /* its address alone: the fabric answers */
static unsigned long now_us = 7000000UL, call_t0, budget_us = BUDGET_US;
static unsigned long deferred_runs, deferred_off, stall_run, stall_run_max;
static long heap_live;
static unsigned long dma_live, dma_bad, reg_bad, kept_calls, log_lines;
static unsigned char cfg[256];
static unsigned long cfg_loc = 0x0A00;  /* 0A:00.0 */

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
    if (dma_live || size > FAB_MEM_BYTES || (FAB_PHYS & (align - 1)) != 0) {
        dma_bad++;
        return 0;
    }
    dma_live = 1;
    *phys = FAB_PHYS;
    memset(fabMem(&F), 0, size);
    return fabMem(&F);
}
void rdcu_plt_dma_free(void *p, unsigned long size)
{
    (void)size;
    if (p != fabMem(&F) || !dma_live) dma_bad++;
    dma_live = 0;
}
void rdcu_plt_dma_keep(void) { kept_calls++; }

static void advance(unsigned long us)
{
    now_us += us;
    F.Host.Stall(&F, us);
}
unsigned long rdcu_plt_ms(void) { return now_us / 1000UL; }
unsigned long rdcu_plt_ticks(void) { return now_us; }
unsigned long rdcu_plt_khz(void) { return 1000UL; }
void rdcu_plt_stall(unsigned long us)
{
    advance(us);
    stall_run += us;
    if (stall_run > stall_run_max) stall_run_max = stall_run;
}
int rdcu_plt_log(const char *line)
{
    (void)line;
    log_lines++;
    return 1;
}
unsigned long rdcu_plt_cfg_read(unsigned long loc, unsigned long off, unsigned long len)
{
    unsigned long v = 0, k;
    if (loc != cfg_loc || off + len > 256) return 0xFFFFFFFFUL;
    for (k = 0; k < len; k++) v |= (unsigned long)cfg[off + k] << (8 * k);
    return v;
}
void rdcu_plt_cfg_write(unsigned long loc, unsigned long off, unsigned long len, unsigned long val)
{
    unsigned long k;
    if (loc != cfg_loc || off + len > 256) return;
    for (k = 0; k < len; k++) cfg[off + k] = (unsigned char)(val >> (8 * k));
}
unsigned long rdcu_plt_pci_last(void) { return 255; }
void rdcu_plt_pci_raise(unsigned long bus) { (void)bus; }
volatile void *rdcu_plt_map(unsigned long phys, unsigned long len)
{
    (void)phys; (void)len;
    return Bar;
}
unsigned long rdcu_plt_rd32(volatile void *base, unsigned long off)
{
    if (base != (volatile void *)Bar) reg_bad++;
    return F.Host.Read32(&F, off);
}
void rdcu_plt_wr32(volatile void *base, unsigned long off, unsigned long val)
{
    if (base != (volatile void *)Bar) reg_bad++;
    F.Host.Write32(&F, off, val);
}
static RDCU_TSV_HOST H;
void rdcu_plt_deferred(void)
{
    deferred_runs++;
    stall_run = 0;                      /* a wait's look: the adapter's busy run ends at it */
    if (rdcu_ctx_current() != H.Ctx) deferred_off++;
}
int rdcu_plt_budget_spent(void)
{
    return now_us - call_t0 >= budget_us;
}

/* ---- the host's side: what lane D3's timer entry does ---- */

static RDCU_TBT *T;
static RDCU_U32 NotBefore;
static unsigned long Parked, Calls;
static unsigned long work_fn(void *a)
{
    (void)a;
    return RdcuTbtWork(T, &NotBefore);
}

/* One timer call: the handle's call made or resumed, with the call's budget.
   Returns RdcuTbtWork's result, RDCU_WORK_PARKED for a parked call. */
static RDCU_U32 timer_call(void)
{
    unsigned long r = 99;
    int k;
    call_t0 = now_us;
    Calls++;
    k = rdcu_ctx_run(H.Ctx, work_fn, 0, &r);
    if (k == RDCU_CTX_PARKED) {
        Parked++;
        return RDCU_WORK_PARKED;
    }
    return k == RDCU_CTX_DONE ? (RDCU_U32)r : 98;
}

/* Calls until the pass ends: a parked call resumed at its due time, or at
   the next millisecond once woken (the cancel word), the time between them
   passing as timer calls do */
static RDCU_U32 drive(unsigned long max_ms)
{
    RDCU_U32 r;
    unsigned long t0 = now_us;
    for (;;) {
        r = timer_call();
        if (r != RDCU_WORK_PARKED) return r;
        if (now_us - t0 > max_ms * 1000UL) return 97;
        do advance(TICK_US); while (!H.Wake && (long)(rdcu_ctx_not_before(H.Ctx) - rdcu_plt_ms()) > 0);
        H.Wake = 0;
    }
}

static RDCU_SETTING Set[RDCU_TBT_SET_COUNT];
static RDCU_TBT_START St;

static void put32(unsigned off, unsigned long v)
{
    int k;
    for (k = 0; k < 4; k++) cfg[off + k] = (unsigned char)(v >> (8 * k));
}

static void t_adapter(void)
{
    RDCU_TBT_NEEDS needs;
    RDCU_TBT_STARTED started;
    RDCU_TBT_ACTION act;
    RDCU_TBT_CARRY carry;
    RDCU_STATUS s = -99;
    struct rdcu_ctx_stats st;
    struct rdcu_ctx *c;
    RDCU_U32 r, i;
    unsigned long actions = 0, polls = 0, t;
    int dev;

    cas = "the adapter on the fake fabric";
    fabInit(&F);
    fabHostMinimal(&F);
    dev = fabDevice(&F, FAB_DEV_USB4);
    fabPlug(&F, 1, dev);
    put32(0x00, 0x16681022UL);          /* an AMD USB4 host interface */
    put32(0x04, 0x00100002UL);
    put32(0x08, 0x0C034000UL);
    put32(0x10, 0xE0000000UL);
    put32(0x2C, 0x00001022UL);

    rdcu_tsv_init(RDCU_TSV_H(&H), RDCU_TSV_CM, cfg_loc, 0);
    CHECK(RdcuTbtCreate(RDCU_TSV_H(&H), &T, &needs) == RDCU_OK && T != RDCU_NULL, "created");
    c = rdcu_ctx_new(needs.WorkStackBytes);
    CHECK(c != 0, "its work context, of the size the creation states");
    H.Ctx = c;

    memset(&St, 0, sizeof(St));
    St.Version = RDCU_CONTRACT_VERSION;
    St.Size = sizeof(St);
    St.Id.Vendor = 0x1022;
    St.Id.Device = 0x1668;
    St.Id.Class = 0x0C0340;
    St.Subsystem = 0x00001022UL;
    St.Bar0.Base = rdcu_plt_map(0xE0000000UL, 0x40000UL);
    St.Bar0.Length = 0x40000;
    St.Bar0.Kind = RDCU_WINDOW_MEMORY;
    for (i = 0; i < RDCU_TBT_SET_COUNT; i++) {
        Set[i].Id = i;
        Set[i].Value = 1;
        Set[i].State = RDCU_SET_FOUND;
    }
    Set[RDCU_TBT_SET_POLL_IDLE_MS].Value = 200;
    Set[RDCU_TBT_SET_CMD_TIMEOUT_MS].Value = 5000;
    Set[RDCU_TBT_SET_APPROVE_TIMEOUT_MS].Value = 10000;
    Set[RDCU_TBT_SET_PREOS_CLEANUP].Value = 0;
    Set[RDCU_TBT_SET_ASM_PCIE7].Value = 0;
    St.Settings = Set;
    St.SettingCount = RDCU_TBT_SET_COUNT;
    St.SettingsVersion = RDCU_TBT_SET_TABLE_VERSION;
    St.ClockResolutionMs = RDCU_TSV_CLOCK_RES_MS;
    St.FineRate = rdcu_tsv_fine_rate();

    /* the start */
    H.Wake = 0;
    CHECK(RdcuTbtAsk(T, RDCU_TBT_ASK_START, &St) == RDCU_OK && H.Wake == 1, "the start asked, the handle woken");
    H.Wake = 0;
    t = now_us;
    budget_us = BUDGET_LOW;
    r = drive(20000);
    budget_us = BUDGET_US;
    CHECK(r == RDCU_WORK_PASS_DONE, "the start's pass ended");
    CHECK(RdcuTbtEnded(T, RDCU_TBT_ASK_START, &s, &started) && s == RDCU_OK, "the start ended well");
    CHECK(started.Kind == RDCU_TBT_KIND_SOFTWARE && started.Ports != 0, "the software connection manager");
    CHECK(Parked != 0, "the start's wait parked past a budget its stalls spent");
    CHECK(deferred_runs != 0 && deferred_off == 0, "inline waits ran the deferred run, on the handle's stack");
    printf("svcfab: the start: %lu ms, %lu timer calls, %lu parked, %lu deferred runs, %lu sleeps\n",
           (now_us - t) / 1000UL, Calls, Parked, deferred_runs, (unsigned long)H.Sleeps);
    while (RdcuTbtNextAction(T, &act)) actions++;

    /* polls: the device router's tunnel and the idle polls, a second of them */
    t = now_us;
    while (now_us - t < 1000000UL) {
        r = drive(5000);
        CHECK(r == RDCU_WORK_IDLE || r == RDCU_WORK_PASS_DONE, "a poll's call ended");
        if (r != RDCU_WORK_IDLE && r != RDCU_WORK_PASS_DONE) break;
        while (RdcuTbtNextAction(T, &act)) actions++;
        polls++;
        do advance(TICK_US); while (!H.Wake && (long)(NotBefore - rdcu_plt_ms()) > 0);
        H.Wake = 0;
    }
    CHECK(polls > 1, "polled more than once in a second");
    printf("svcfab: polls %lu, actions %lu\n", polls, actions);

    /* the stop, and the teardown as rdcutbt.h orders it */
    CHECK(RdcuTbtAsk(T, RDCU_TBT_ASK_STOP, RDCU_NULL) == RDCU_OK, "the stop asked");
    for (i = 0; i < 4; i++) {
        r = drive(20000);
        if (r == RDCU_WORK_IDLE && RdcuTbtEnded(T, RDCU_TBT_ASK_STOP, &s, RDCU_NULL)) break;
    }
    CHECK(i < 4 && s == RDCU_OK, "the stop ended, its block given back");
    CHECK(RdcuTbtCarry(T, &carry) == RDCU_OK, "what it hands on read");
    CHECK(RdcuTbtDestroy(T) == RDCU_OK, "destroyed");
    CHECK(!rdcu_ctx_parked(c), "the context not parked at the end");
    rdcu_ctx_stats(c, &st);
    printf("svcfab: the work stack %lu of %lu bytes used; the longest stall run %lu us (stated %lu)\n",
           st.used, st.bytes, stall_run_max, (unsigned long)needs.LongestRunUs);
    CHECK(st.canary_bad == 0 && st.used < st.bytes, "the stack's bottom untouched");
    CHECK(rdcu_ctx_free(c) == 1, "the context given back after the destruction");
    CHECK(heap_live == 0, "nothing of the heap left");
    CHECK(dma_live == 0 && dma_bad == 0 && kept_calls == 0, "the block given back, never kept");
    CHECK(reg_bad == 0, "every register through the window given");
    CHECK(H.OffContext == 0 && H.Refused == 0, "no wait off its context, no access refused");
    CHECK(log_lines != 0, "the adapter's lines taken");
}

int main(void)
{
    t_adapter();
    printf("svcfab: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
