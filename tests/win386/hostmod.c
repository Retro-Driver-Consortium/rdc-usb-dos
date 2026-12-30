/* Exercise the linked Win386 policy and the pinned pump and stack switch. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "hostclk.c"

#include "rdcuvexe.c"
#include "rdcuvpol.c"
#include "pooltrace.h"

#define CHECK(cond) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #cond); \
        exit(1); \
    } \
} while (0)

#define IRQ_ON 0x200UL
#define MODEL_BASE 0xFFFFFFFCUL
struct RdcuCtl { unsigned id; };

static u32 irq_flags = IRQ_ON, raw_count, raw_step;
static u32 ms_tick, event_handle;
static struct { u32 handle, delay; } periodic, oneshot;
static u32 next_handle = 1;

u8 inb(u16 port)
{
    (void)port;
    CHECK(0);
    return 0;
}

void outb(u16 port, u8 value)
{
    (void)port;
    (void)value;
    CHECK(0);
}

u32 cpu_flags(void)
{
    return irq_flags;
}

u32 cpu_save_cli(void)
{
    u32 old = irq_flags;
    irq_flags = 0;
    return old;
}

void cpu_restore(u32 flags)
{
    irq_flags = flags;
}

void cpu_tsc(u32 *t)
{
    t[0] = elapsed_ms;
    t[1] = 0;
}

u32 __cdecl rdcu_vmm_time(void)
{
    raw_count += raw_step;
    return raw_count;
}

u32 __cdecl vtd_real_time(void)
{
    CHECK(rdcv_clock_has_vtd());
    return rdcu_vmm_time();
}

/* A core's deadlines are on a clock of their own, as on Windows 3.0, where the pump's may
   catch up a lost timer period that this one never lost. */
static u32 core_ahead = 7000;
RDCU_U32 RdcuSvcClockMs(void)
{
    return rdcv_ms() + core_ahead;
}

/* Distinct bodies keep Watcom from merging these callback addresses. */
void __cdecl thk_timer(void) { CHECK(!"timer thunk invoked"); }
void __cdecl thk_event(void) { CHECK(!"event thunk invoked"); }
void __cdecl thk_defer(void) { CHECK(!"defer thunk invoked"); }

u32 __cdecl vmm_set_timeout(u32 ms, void *fn, u32 ref)
{
    CHECK(ref == 0 && !irq_flags);
    if (fn == thk_timer) {
        CHECK(!periodic.handle && ms == RDCU_VXD_HEARTBEAT);
        periodic.handle = next_handle++;
        periodic.delay = ms;
        return periodic.handle;
    }
    CHECK(fn == thk_defer && !oneshot.handle && ms);
    oneshot.handle = next_handle++;
    oneshot.delay = ms;
    return oneshot.handle;
}

void __cdecl vmm_cancel_timeout(u32 handle)
{
    CHECK(handle != 0 && !irq_flags);
    if (handle == oneshot.handle)
        oneshot.handle = 0;
    else {
        CHECK(handle == periodic.handle);
        periodic.handle = 0;
    }
}

u32 __cdecl vmm_global_event(void *fn, u32 ref)
{
    CHECK(fn == thk_event && ref == 0 && !event_handle && !irq_flags);
    return event_handle = next_handle++;
}

void __cdecl vmm_cancel_event(u32 handle)
{
    CHECK(handle == event_handle && !irq_flags);
    event_handle = 0;
}

static void dispatch(void)
{
    CHECK(event_handle && irq_flags == IRQ_ON);
    event_handle = 0;
    vxd_event(0, NULL);
    CHECK(irq_flags == IRQ_ON);
}

static void tick_to(u32 ms)
{
    raw_count += (ms - ms_tick) * (rdcv_clock_has_vtd() ? 1194UL : 1UL);
    ms_tick = ms;
}

static void fire_deadline(u32 ms)
{
    CHECK(oneshot.handle && ms - ms_tick >= oneshot.delay);
    tick_to(ms);
    oneshot.handle = 0;
    vxd_defer(0, NULL);
    dispatch();
}

static unsigned deferred_calls[2], work_calls[2], inside_wait;
static RDCV_EVENT signal;
static u32 waited = 99;

/* The heap unit's scrub, which the ordinary pump never asks for. */
int rdcv_dma_needs_scrub(void) { CHECK(0); return 0; }
u32 rdcv_dma_scrub_tail(u32 *charged) { (void)charged; CHECK(0); return 0; }

static void defer_core(RDCU_CTL *ctl)
{
    CHECK(irq_flags == IRQ_ON);
    ++deferred_calls[ctl->id];
}

static RDCU_U32 work_core(RDCU_CTL *ctl, RDCU_U32 *not_before)
{
    static u32 asked;
    unsigned id = ctl->id;
    u32 flags;
    CHECK(irq_flags == IRQ_ON);
    CHECK(!rdcu_exec_can_power(id));
    ++work_calls[id];
    if (id == 1) {
        CHECK(!inside_wait);
        return RDCU_WORK_IDLE;
    }
    switch (work_calls[id]) {
    case 1:
        rdcu_exec_wake(id);             /* a wake published mid-pass */
        *not_before = RdcuSvcClockMs() + 100;
        return RDCU_WORK_PARKED;
    case 2:
        *not_before = asked = RdcuSvcClockMs() + 5;
        return RDCU_WORK_PASS_DONE;
    case 3:
        CHECK((s32)(RdcuSvcClockMs() - asked) >= 0);     /* not called before the core's own time */
        flags = rdcv_lock();
        CHECK(rdcu_exec_wait(NULL, 0, 20, NULL) == RDCU_WAIT_CANCELLED);
        CHECK(!irq_flags);
        rdcv_unlock(flags);
        if (!rdcv_clock_has_vtd())
            raw_step = 1;               /* two of them are the budget */
        inside_wait = 1;
        waited = rdcu_exec_wait(&signal, 1, 20, &work_slots[0].cancel);
        inside_wait = 0;
        return RDCU_WORK_IDLE;
    }
    return RDCU_WORK_IDLE;
}

static int request_done(void *context)
{
    (void)context;
    return work_calls[0] == 2 && work_calls[1] == 1;
}

static void executor_model(void)
{
    RDCU_STARTED started = { 40, 9, 0, 4096 };
    RDCU_CTL jobs[] = { { 0 }, { 1 } };
    CHECK(host.period_ms == 10 && host.budget_ms == 2);
    clock_started = 0;
    elapsed_ms = MODEL_BASE;            /* roll the scheduling clock in this test */
    fraction = 0;
    raw_count = 0xFFFFFF00UL;
    rdcu_exec_init();
    started.WorkStackBytes = sizeof(worker_stack);
    CHECK(!rdcu_exec_attach(0, &jobs[0], &started, work_core, defer_core));
    started.WorkStackBytes = 4096;
    CHECK(rdcu_exec_attach(0, &jobs[0], &started, work_core, defer_core));
    started.WorkPeriodMs = 4;
    CHECK(rdcu_exec_attach(1, &jobs[1], &started, work_core, defer_core));
    CHECK(!rdcu_exec_attach(1, &jobs[1], &started, work_core, defer_core));
    rdcv_exec_arm();
    rdcv_deferred_ready(1);
    CHECK(periodic.handle && !event_handle);

    CHECK(!rdcu_exec_can_power(RDCU_VXD_CONTROLLERS));
    rdcu_exec_wake(RDCU_VXD_CONTROLLERS);
    rdcu_exec_kick(RDCU_VXD_CONTROLLERS);
    rdcu_exec_defer(RDCU_VXD_CONTROLLERS, 0);
    rdcu_exec_cancel(RDCU_VXD_CONTROLLERS, RDCU_CANCEL_GONE);
    CHECK(rdcu_exec_wait(NULL, 0, 0, NULL) == RDCU_WAIT_CANCELLED);     /* off the work stack */
    CHECK(!event_handle && irq_flags == IRQ_ON);

    /* Deadline order crosses wrap. A later publication leaves slot 0 due first. */
    rdcu_exec_defer(0, 9);
    rdcu_exec_defer(0, 3);
    rdcu_exec_defer(0, 8);
    rdcu_exec_defer(1, 11);
    CHECK(event_handle && rdcv_sync_begin() == RDCV_OK);
    /* The caller owns the pump while the queued global event stays pending. */
    CHECK(rdcv_pump_until(request_done, NULL, NULL, 0) == 1);
    CHECK(work_calls[0] == 2 && work_calls[1] == 1);
    CHECK(deferred_calls[0] == 1 && deferred_calls[1] == 1);
    CHECK(rdcu_exec_can_power(0) && oneshot.delay == 3);
    if (event_handle)
        dispatch();
    fire_deadline(3);
    CHECK(deferred_calls[0] == 2 && deferred_calls[1] == 1);
    CHECK(work_calls[0] == 2 && work_calls[1] == 1 && oneshot.delay == 1);
    fire_deadline(4);
    CHECK(rdcv_ms() == 0);
    CHECK(work_calls[1] == 2 && work_calls[0] == 2);
    CHECK(oneshot.delay == 1);

    /* Kick serves deferred work at the same tick, including while parked. */
    {
        unsigned before = deferred_calls[1];
        CHECK(worker_parked);
        rdcu_exec_kick(1);
        dispatch();
        if (event_handle)
            dispatch();
        CHECK(deferred_calls[1] == before + 1);
        CHECK(worker_parked && work_calls[1] == 2 && rdcv_ms() == 0);
    }

    /* Force the in-call wait to see a spent budget, then wake it by cancelling. */
    core_ahead -= 2;
    fire_deadline(5);
    CHECK(work_calls[0] == 2 && worker_parked && oneshot.delay == 2);  /* not due by the core's clock */
    raw_step = rdcv_clock_has_vtd() ? 50 : 0;
    fire_deadline(7);
    raw_step = 0;
    CHECK(inside_wait && !rdcu_exec_can_power(0) && waited == 99);
    rdcu_exec_wake(1);
    dispatch();
    CHECK(inside_wait && work_calls[1] == 2);
    signal.signaled = 1;
    rdcu_exec_cancel(0, RDCU_CANCEL_GONE);
    rdcu_exec_cancel(0, RDCU_CANCEL_STOPPING);
    dispatch();
    CHECK(waited == RDCU_WAIT_CANCELLED && signal.signaled == 1 && !inside_wait);
    CHECK(work_slots[0].cancel == RDCU_CANCEL_GONE && rdcu_exec_can_power(0));
    CHECK(periodic.handle);
    tick_to(10);
    periodic.handle = 0;
    vxd_timer(0, NULL);
    CHECK(periodic.handle && periodic.delay == RDCU_VXD_HEARTBEAT);
    dispatch();
    CHECK(work_calls[0] == 4 && work_slots[0].settled);
    rdcu_exec_kick(1);
    CHECK(rdcv_exec_stop() == RDCV_OK);
    CHECK(!event_handle && !periodic.handle && !oneshot.handle);
    rdcu_exec_wake(1);
    CHECK(!event_handle);
}

static unsigned allocation_call, refused_mask, released, highest, dma_flags;
static u32 physical, linear, handles[8], free_log[8];

u32 __cdecl vmm_page_alloc(u32 pages, u32 align, u32 max, u32 flags, u32 *phys, u32 *lin)
{
    unsigned i = allocation_call++;
    CHECK(i < ARRAY_SIZE(handles) && align == 0 && pages != 0);
    if (refused_mask & (1U << i))
        return 0;
    *phys = max ? physical : 0;
    *lin = max ? linear : 0x01000000UL;
    if (!max)
        CHECK(flags == 0x09);
    if (max) {
        highest = (unsigned)max;
        dma_flags = (unsigned)flags;
    }
    handles[i] = 1;
    return i + 1;
}

void __cdecl vmm_page_free(u32 handle)
{
    CHECK(handle && handles[handle - 1]);
    handles[handle - 1] = 0;
    free_log[released++] = handle;
}

static void pool_begin(u32 base, unsigned refuses)
{
    memset(handles, 0, sizeof(handles));
    allocation_call = released = 0;
    refused_mask = refuses;
    physical = base;
    linear = 0x10000000UL;
}

static struct { u32 phys, bytes; } free_runs[4];

static void put_run(void *ctx, unsigned i, u32 phys, u32 bytes)
{
    CHECK(ctx == free_runs && i < ARRAY_SIZE(free_runs));
    free_runs[i].phys = phys;
    free_runs[i].bytes = bytes;
}

/* The free runs, for the camera's admission: by physical address, in order. */
static void pool_runs_model(void)
{
    static unsigned char backing[9 * 4096];
    RDCU_VXD_POOL pool = { 0 };
    RDCU_VPOOL_BLOCK block = { 4096, 4096, 0 };
    u32 at[3];

    CHECK(!rdcu_pool_dma_runs(&pool, free_runs, 4, put_run));   /* no pool */
    CHECK(rdcu_pool_adopt(&pool, ((u32)backing + 4095) & ~4095UL, 0x01000000UL, 8 * 4096));
    CHECK(rdcu_pool_dma_runs(&pool, free_runs, 4, put_run) == 1);
    CHECK(free_runs[0].phys == 0x01000000UL && free_runs[0].bytes == 8 * 4096);
    CHECK(rdcu_pool_dma(&pool, &block, &at[0]) && rdcu_pool_dma(&pool, &block, &at[1]) &&
          rdcu_pool_dma(&pool, &block, &at[2]) && rdcu_pool_dma_drop(&pool, at[1]));
    CHECK(rdcu_pool_dma_runs(&pool, free_runs, 4, put_run) == 2);
    CHECK(free_runs[0].phys == 0x01001000UL && free_runs[0].bytes == 4096);
    CHECK(free_runs[1].phys == 0x01003000UL && free_runs[1].bytes == 5 * 4096);
    CHECK(rdcu_pool_dma_runs(&pool, free_runs, 1, put_run) == 1);
}

/* A busy dock beside the computer's own controller (record 0034, section
   4.5): each xHCI's rings are 102 pages. The dock's memory lies in the end of
   the block alone, and everything below it stays the computer's own. */
static void pool_dock(void)
{
    static unsigned char store[513 * 4096];
    static RDCU_VXD_POOL dock;
    RDCU_VPOOL_BLOCK rings = { 102 * 4096UL, 4096, 0 }, page = { 4096, 4096, 0 };
    u32 linear = ((u32)store + 4095) & ~4095UL, phys, last = 0, end;
    unsigned got, own_got, total;

    for (total = 256; total <= 512; total += 256) {
        memset(&dock, 0, sizeof(dock));
        CHECK(rdcu_pool_adopt(&dock, linear, 0x02000000UL, total * 4096UL));
        end = 0x02000000UL + (total == 256 ? 256U - 120U : 256U) * 4096UL;
        /* the dock first: what it takes leaves the block's start free */
        CHECK(rdcu_pool_dma_for(&dock, &page, &phys, 1) != NULL && phys >= end);
        CHECK(rdcu_pool_dma_drop(&dock, phys));
        CHECK(rdcu_pool_dma_for(&dock, &rings, &phys, 0) != NULL);
        CHECK(rdcu_pool_dma_for(&dock, &rings, &phys, 1) != NULL && phys >= end);
        for (got = 0; rdcu_pool_dma_for(&dock, &page, &phys, 1) != NULL; ++got) {
            CHECK(phys >= end);
            last = phys;
        }
        CHECK(got == (total == 256 ? 18U : 154U));
        for (own_got = 0; rdcu_pool_dma_for(&dock, &page, &phys, 0) != NULL; ++own_got)
            ;
        CHECK(own_got == (total == 256 ? 34U : 154U));
        CHECK(rdcu_pool_dma_drop(&dock, last));
        CHECK(rdcu_pool_dma_for(&dock, &page, &phys, 1) != NULL && phys == last);
    }
}

static void pool_model(void)
{
    static const RDCU_VPOOL_BLOCK bare_trace[] = {
        { 409600, 4096, 0x80000000UL }, { 4672, 4096, 0x80000000UL }
    };
    static const RDCU_POOL_NEED bare = { 435168UL, ARRAY_SIZE(bare_trace), bare_trace };
    static unsigned char backing[3 * 4096];
    RDCU_VXD_POOL pool = { 0 };
    RDCU_VPOOL_BLOCK block = { 4096, 4096, 65536 };
    unsigned line, fault, i;
    u32 first, second;

    pool_begin(0x08000000UL, 0);
    CHECK(rdcu_pool_open(&pool, &dos_trace));
    CHECK(pool.heap_bytes + pool.dma_pages * 4096 == 3840UL * 1024);
    CHECK(highest == 0x100000 && dma_flags == 15);
    rdcu_pool_close(&pool);
    CHECK(released == 2 && free_log[0] == 2 && free_log[1] == 1);

    pool_begin(0x08000000UL, 1);
    CHECK(!rdcu_pool_open(&pool, &dos_trace) && allocation_call == 1);

    for (line = 0; line <= RDCU_POOL_DMA_PAGES; ++line) {
        pool_begin(0x80000000UL - line * 4096UL, 0);
        CHECK(rdcu_pool_open(&pool, &dos_trace) && pool.dma_pages == RDCU_POOL_DMA_PAGES);
        rdcu_pool_close(&pool);
        CHECK(released == 2);
    }

    /* Every crossing location within the lower candidate's DMA reservation. */
    for (line = 0; line <= 204; ++line) {
        pool_begin(0x80000000UL - line * 4096UL, 1);
        CHECK(rdcu_pool_open(&pool, &bare) && pool.dma_pages == 204);
        rdcu_pool_close(&pool);
        CHECK(released == 2);
    }

    /* Refuse each allocation position, including both steps of fallback. */
    for (fault = 0; fault < 4; ++fault) {
        pool_begin(0x08000000UL, (1U << fault) | (fault >= 2 ? 2 : 0));
        if (fault < 2) {
            CHECK(rdcu_pool_open(&pool, &bare) && pool.dma_pages == 204);
            rdcu_pool_close(&pool);
        } else {
            CHECK(!rdcu_pool_open(&pool, &bare));
        }
        for (i = 0; i < allocation_call; ++i)
            CHECK(!handles[i]);
    }

    pool_begin(0x100000000ULL - RDCU_POOL_DMA_PAGES * 4096UL, 0);
    CHECK(rdcu_pool_open(&pool, &dos_trace));
    rdcu_pool_close(&pool);

    pool_begin(0xFFFFF000UL, 0);
    CHECK(!rdcu_pool_open(&pool, &bare) && released == 4);
    pool_begin(0x10000000UL, 0);
    linear = 0x10000001UL;
    CHECK(!rdcu_pool_open(&pool, &bare) && released == 4);

    /* Use real host storage for the block operations and test reuse/retention. */
    pool_begin(0x0100F000UL, 0);
    CHECK(rdcu_pool_open(&pool, &bare));
    pool.dma_linear = ((u32)backing + 4095) & ~4095UL;
    pool.dma_pages = 2;
    block.bytes = 4097;
    CHECK(!rdcu_pool_dma(&pool, &block, &first));
    block.bytes = 4096;
    block.alignment = 65536;
    memset((void *)pool.dma_linear, 0xA5, 8192);
    CHECK(rdcu_pool_dma(&pool, &block, &second) != NULL && second == 0x01010000UL);
    CHECK(*(unsigned char *)(pool.dma_linear + 4096) == 0);
    CHECK(rdcu_pool_dma_drop(&pool, second));
    CHECK(rdcu_pool_dma(&pool, &block, &second) != NULL && second == 0x01010000UL);
    CHECK(rdcu_pool_dma_keep(&pool, second));
    CHECK(!rdcu_pool_dma_drop(&pool, second) && handles[1]);
    block.alignment = 4096;
    CHECK(rdcu_pool_dma(&pool, &block, &first) != NULL && first == physical);
    CHECK(!rdcu_pool_dma(&pool, &block, &first));
    rdcu_pool_close(&pool);
    CHECK(released == 1 && handles[1] && !handles[0]);
    CHECK(!rdcu_pool_open(&pool, &bare));
    pool_dock();
}

int main(void)
{
    executor_model();
    pool_model();
    pool_runs_model();
    printf("Win386 host model (%04X): executor and pool passed\n", RDCU_VMM_TARGET);
    return 0;
}
