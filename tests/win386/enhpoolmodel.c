/* Enhanced-mode pool fixture, design record 0010, sections 6.3 and 19.3. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#define PAGE 4096u
#define MAX_PHYS_PAGE 0xFFFFFu
#define FOUR_GB (UINT64_C(1) << 32)
#define COUNT(a) (sizeof(a) / sizeof((a)[0]))
#define CHECK(label, condition) do { \
    ++checks; \
    if (!(condition)) { \
        fprintf(stderr, "FAIL %s\n", label); \
        exit(1); \
    } \
} while (0)

enum result { OK, INVALID, EXHAUSTED };

struct request {
    uint32_t bytes, alignment, boundary, last_address;
};

struct pool {
    uint64_t heap_bytes, heap_used;
    uint32_t dma_base, dma_pages, dma_next;
    int active, locked, keep;
};

static unsigned checks;

static int vmm_span_fits(uint32_t first_page, uint32_t pages)
{
    return pages && (uint64_t)first_page + pages - 1 <= MAX_PHYS_PAGE;
}

static int xms_span_fits(uint32_t base, uint32_t pages)
{
    return !(base % PAGE) && pages && pages <= UINT32_MAX / PAGE &&
           (uint64_t)base + (uint64_t)pages * PAGE <= FOUR_GB;
}

static struct pool pool_open(uint32_t vmm_pages, uint32_t dma_base,
                             uint32_t dma_pages)
{
    struct pool pool = {0};

    pool.heap_bytes = (uint64_t)vmm_pages * PAGE;
    if (xms_span_fits(dma_base, dma_pages)) {
        pool.dma_base = dma_base;
        pool.dma_pages = dma_pages;
        pool.active = pool.locked = 1;
    }
    return pool;
}

static enum result heap_take(struct pool *pool, uint32_t bytes, uint64_t *offset)
{
    if (!bytes)
        return INVALID;
    if (bytes > pool->heap_bytes - pool->heap_used)
        return EXHAUSTED;
    *offset = pool->heap_used;
    pool->heap_used += bytes;
    return OK;
}

static int power_of_two(uint32_t value)
{
    return value && !(value & (value - 1));
}

static enum result dma_take(struct pool *pool, const struct request *req,
                            uint32_t *phys)
{
    uint32_t page, pages;

    if (!req->bytes || !power_of_two(req->alignment) ||
        (req->boundary && (!power_of_two(req->boundary) ||
                           req->bytes > req->boundary)))
        return INVALID;

    if (!pool->active)
        return EXHAUSTED;
    pages = (uint32_t)(((uint64_t)req->bytes + PAGE - 1) / PAGE);
    for (page = pool->dma_next; pages <= pool->dma_pages - page; ++page) {
        uint64_t start = (uint64_t)pool->dma_base + (uint64_t)page * PAGE;
        uint64_t end = start + req->bytes - 1;

        if ((start & (req->alignment - 1)) || end > req->last_address)
            continue;
        if (req->boundary && start / req->boundary != end / req->boundary)
            continue;
        pool->dma_next = page + pages;
        *phys = (uint32_t)start;
        return OK;
    }
    return EXHAUSTED;
}

/* The pinned helper does not recycle DMA. Whether RdcuSvcDmaFree can
 * return pages after a proved halt or fence is open for the extension.
 */
static void dma_free(struct pool *pool, uint32_t phys)
{
    (void)pool;
    (void)phys;
}

static void dma_keep(struct pool *pool)
{
    pool->keep = 1;
}

static void pool_end(struct pool *pool, int safe_to_release)
{
    pool->active = 0;
    pool->heap_bytes = pool->heap_used = 0;
    if (!safe_to_release)
        dma_keep(pool);
    if (!pool->keep) {
        pool->dma_base = pool->dma_pages = pool->dma_next = 0;
        pool->locked = 0;
    }
}

struct rung {
    uint32_t vmm_pages, dma_pages;
};

/* Sizes, budgets and traces are fixtures awaiting the section 19.3 readings. */
static const struct rung rungs[] = {{256, 48}, {128, 24}, {64, 12}};

struct budget {
    unsigned ram_mb;
    uint32_t vmm_pages, xms_pages;
};

static const struct budget machines[] = {
    {4, 64, 12}, {8, 128, 24}, {16, 256, 48}
};

#define DMA_BASE 0x20C000u
#define REQUEST(bytes, alignment, boundary) {bytes, alignment, boundary, UINT32_MAX}
#define UHCI_TRACE \
    REQUEST(4 * PAGE, PAGE, 0x10000u), REQUEST(8, 16, 0), \
    REQUEST(4 * PAGE, 4 * PAGE, 0x10000u)
#define OHCI_TRACE \
    REQUEST(5 * PAGE, PAGE, 0x10000u), REQUEST(8, 16, 0), \
    REQUEST(4 * PAGE, 4 * PAGE, 0x10000u)

static const struct request uhci[] = {UHCI_TRACE};
static const struct request ohci[] = {OHCI_TRACE};
static const struct request both[] = {UHCI_TRACE, OHCI_TRACE};

struct demand {
    uint32_t heap_peak;
    const struct request *dma;
    size_t dma_count;
};

static const struct demand sets[] = {
    {16 * PAGE, uhci, COUNT(uhci)}, {16 * PAGE, ohci, COUNT(ohci)},
    {33 * PAGE, both, COUNT(both)}
};

static int trace_fits(const struct rung *rung, const struct demand *set)
{
    struct pool pool = pool_open(rung->vmm_pages, DMA_BASE, rung->dma_pages);
    uint64_t offset;
    uint32_t phys;
    size_t i;

    if (heap_take(&pool, set->heap_peak, &offset) != OK)
        return 0;
    for (i = 0; i < set->dma_count; ++i)
        if (dma_take(&pool, &set->dma[i], &phys) != OK)
            return 0;
    return 1;
}

static const struct rung *choose_rung(const struct budget *budget,
                                      const struct demand *set)
{
    size_t i;

    for (i = 0; i < COUNT(rungs); ++i) {
        const struct rung *rung = &rungs[i];

        if (rung->vmm_pages <= budget->vmm_pages &&
            rung->dma_pages <= budget->xms_pages && trace_fits(rung, set))
            return rung;
    }
    return NULL;
}

enum event { DECLINE, DOS_STOP, PRIOR_CHAIN, OFFER, DEVICE_DECLINE, PREPARED };

struct handover {
    const struct rung *rung;
    enum event events[3];
    unsigned count;
    unsigned xms_allocated, xms_locked, partial_releases;
    unsigned dos_gate_open, heap_pages, dma_pages;
};

/* Record only the pool-related preflight and admission milestones. */
static struct handover startup(const struct budget *budget,
                               const struct demand *set,
                               int xms_alloc_ok, int xms_lock_ok,
                               uint32_t vmm_grant, uint32_t first_page,
                               uint32_t saved_bar, uint32_t current_bar)
{
    struct handover run = {0};

    run.dos_gate_open = 1;
    run.rung = choose_rung(budget, set);
    run.xms_allocated = run.rung && xms_alloc_ok;
    run.xms_locked = run.xms_allocated && xms_lock_ok;
    if (!run.xms_locked) {
        run.partial_releases = run.xms_allocated;
        run.xms_allocated = 0;
        run.events[run.count++] = DECLINE;
        run.events[run.count++] = DOS_STOP;
        run.events[run.count++] = PRIOR_CHAIN;
        return run;
    }

    run.dos_gate_open = 0;
    run.events[run.count++] = DOS_STOP;
    run.events[run.count++] = OFFER;
    if (saved_bar != current_bar || vmm_grant < run.rung->vmm_pages ||
        !vmm_span_fits(first_page, run.rung->vmm_pages))
        run.events[run.count++] = DEVICE_DECLINE;
    else {
        run.events[run.count++] = PREPARED;
        run.heap_pages = run.rung->vmm_pages;
        run.dma_pages = run.rung->dma_pages;
    }
    return run;
}

static void test_heap(void)
{
    struct pool pool = pool_open(16, DMA_BASE, 4);
    const struct request one_byte = REQUEST(1, 1, 0);
    uint64_t offset = UINT64_MAX;
    uint32_t phys;

    CHECK("heap uses the entire VMM grant", pool.heap_bytes == 16 * PAGE);
    CHECK("zero heap request is invalid", heap_take(&pool, 0, &offset) == INVALID);
    CHECK("first heap allocation starts in VMM", heap_take(&pool, 64, &offset) == OK &&
          offset == 0);
    CHECK("heap can use its last byte", heap_take(&pool, 16 * PAGE - 64, &offset) == OK &&
          offset == 64);
    CHECK("heap exhaustion preserves offset", heap_take(&pool, 1, &offset) == EXHAUSTED &&
          offset == 64);
    CHECK("full heap leaves separate XMS intact",
          dma_take(&pool, &one_byte, &phys) == OK &&
          phys == DMA_BASE && pool.dma_next == 1);
    pool = pool_open(15, DMA_BASE, 4);
    CHECK("heap request larger than the grant is exhausted",
          heap_take(&pool, 15 * PAGE + 1, &offset) == EXHAUSTED && offset == 64);
    CHECK("heap can fill an odd-sized grant after a refusal",
          heap_take(&pool, 15 * PAGE, &offset) == OK && offset == 0);
}

static void test_address_ranges(void)
{
    const struct request last_pages = REQUEST(2 * PAGE, PAGE, 0);
    const struct request short_limit = {PAGE, PAGE, 0, DMA_BASE + PAGE - 2};
    const struct request exact_limit = {PAGE, PAGE, 0, DMA_BASE + PAGE - 1};
    struct pool pool = pool_open(16, 0xFFFFE000u, 2);
    uint32_t phys = 0;

    CHECK("highest physical page accepted", vmm_span_fits(0xFFFFEu, 2));
    CHECK("next physical page rejected", !vmm_span_fits(0xFFFFFu, 2));
    CHECK("empty VMM grant rejected", !vmm_span_fits(0, 0));
    CHECK("XMS may end at last byte below 4 GB", pool.locked &&
          dma_take(&pool, &last_pages, &phys) == OK &&
          phys == 0xFFFFE000u);
    CHECK("XMS crossing 4 GB rejected", !xms_span_fits(0xFFFFF000u, 2));
    CHECK("4 GB byte count cannot fit the descriptor", !xms_span_fits(0, 0x100000u));
    CHECK("empty XMS span rejected", !xms_span_fits(DMA_BASE, 0));
    CHECK("unaligned XMS rejected", !xms_span_fits(DMA_BASE + 1024, 1));

    pool = pool_open(16, DMA_BASE, 4);
    CHECK("address limit constrains last byte",
          dma_take(&pool, &short_limit,
                   &phys) == EXHAUSTED && phys == 0xFFFFE000u && pool.dma_next == 0);
    CHECK("address limit includes last byte",
          dma_take(&pool, &exact_limit,
                   &phys) == OK && phys == DMA_BASE);
}

static enum result dma_request(struct pool *pool, uint32_t bytes, uint32_t alignment,
                               uint32_t boundary, uint32_t *phys)
{
    struct request request = REQUEST(0, 0, 0);

    request.bytes = bytes;
    request.alignment = alignment;
    request.boundary = boundary;
    return dma_take(pool, &request, phys);
}

static void test_dma(void)
{
    struct pool pool = pool_open(16, 0x20F000u, 8);
    uint32_t phys = 0;

    CHECK("64 KB crossing skipped",
          dma_request(&pool, PAGE + 1, PAGE, 0x10000u, &phys) == OK && phys == 0x210000u && pool.dma_next == 3);
    CHECK("alignment uses physical base",
          dma_request(&pool, 1, 4 * PAGE, 0, &phys) == OK &&
          phys == 0x214000u && pool.dma_next == 6);
    dma_free(&pool, phys);
    CHECK("DMA free does not recycle pages",
          dma_request(&pool, 1, PAGE, 0, &phys) == OK &&
          phys == 0x215000u);
    CHECK("last DMA page is usable",
          dma_request(&pool, 1, PAGE, 0, &phys) == OK &&
          phys == 0x216000u);
    CHECK("DMA exhaustion preserves cursor and output",
          dma_request(&pool, 1, PAGE, 0, &phys) == EXHAUSTED &&
          phys == 0x216000u && pool.dma_next == 8);

    pool = pool_open(16, DMA_BASE, 4);
    CHECK("oversize valid request is exhaustion",
          dma_request(&pool, UINT32_MAX, PAGE, 0, &phys) == EXHAUSTED);
    CHECK("zero size is invalid",
          dma_request(&pool, 0, PAGE, 0, &phys) == INVALID);
    CHECK("zero alignment is invalid",
          dma_request(&pool, 1, 0, 0, &phys) == INVALID);
    CHECK("non-power-of-two alignment is invalid",
          dma_request(&pool, 1, 3, 0, &phys) == INVALID);
    CHECK("non-power-of-two boundary is invalid",
          dma_request(&pool, 1, PAGE, 3 * PAGE, &phys) == INVALID);
    CHECK("request wider than boundary is invalid",
          dma_request(&pool, PAGE + 1, PAGE, PAGE, &phys) == INVALID);
    CHECK("invalid requests preserve cursor and output",
          pool.dma_next == 0 && phys == 0x216000u);
    CHECK("request may end exactly at boundary",
          dma_request(&pool, 4 * PAGE, PAGE, 0x10000u, &phys) == OK && phys == DMA_BASE && pool.dma_next == 4);
}

static void test_keep(void)
{
    struct pool pool = pool_open(16, DMA_BASE, 4);
    uint32_t phys;

    CHECK("DMA allocated before keep",
          dma_request(&pool, 1, PAGE, 0, &phys) == OK);
    dma_keep(&pool);
    dma_keep(&pool);
    pool_end(&pool, 1);
    CHECK("keep holds entire XMS block while heap is released",
          pool.keep && pool.locked && pool.dma_base == DMA_BASE &&
          pool.dma_pages == 4 && pool.dma_next == 1 && !pool.heap_bytes);

    CHECK("retained XMS is closed to allocation",
          dma_request(&pool, 1, PAGE, 0, &phys) == EXHAUSTED &&
          pool.dma_next == 1 && phys == DMA_BASE);

    pool = pool_open(16, DMA_BASE, 4);
    pool_end(&pool, 0);
    CHECK("missing shutdown proof retains XMS", pool.keep && pool.locked &&
          pool.dma_pages == 4 && !pool.heap_bytes);

    pool = pool_open(16, DMA_BASE, 4);
    pool_end(&pool, 1);
    CHECK("proved shutdown releases both ranges", !pool.locked &&
          !pool.dma_pages && !pool.heap_bytes);
}

static void test_rungs(void)
{
    static const uint32_t expected[][3] = {{64, 0, 0}, {128, 128, 128}, {256, 256, 256}};
    const struct budget xms_limited = {16, 256, 12};
    const struct demand over_budget = {257 * PAGE, uhci, COUNT(uhci)};
    size_t i, j;

    for (i = 0; i < COUNT(machines); ++i) {
        for (j = 0; j < COUNT(sets); ++j) {
            const struct rung *rung = choose_rung(&machines[i], &sets[j]);
            uint32_t chosen = rung ? rung->vmm_pages : 0;

            if (chosen != expected[i][j])
                fprintf(stderr, "%u MB, controller set %zu: got %u pages, want %u\n",
                        machines[i].ram_mb, j, chosen, expected[i][j]);
            CHECK("rung matches capacity and controller trace", chosen == expected[i][j]);
        }
    }
    CHECK("XMS budget can force a lower rung", choose_rung(&xms_limited, &sets[0]) == &rungs[2]);
    CHECK("OHCI alignment and boundary loss exclude the lowest rung",
          !trace_fits(&rungs[2], &sets[1]));
    CHECK("combined heap and DMA fit the middle rung", trace_fits(&rungs[1], &sets[2]));
    CHECK("largest rung can still decline an oversized set",
          choose_rung(&machines[2], &over_budget) == NULL);
}

static int declined_before_stop(const struct handover *run)
{
    return run->count == 3 && run->events[0] == DECLINE &&
           run->events[1] == DOS_STOP && run->events[2] == PRIOR_CHAIN &&
           !run->xms_allocated && !run->xms_locked;
}

static void test_startup(void)
{
    struct handover run = startup(&machines[0], &sets[1], 1, 1, 64, 0xFFFC0u, 0xC041, 0xC041);

    CHECK("no rung declines before DOS stop and hardware access",
          !run.rung && declined_before_stop(&run) && !run.partial_releases);
    run = startup(&machines[0], &sets[0], 0, 1, 64, 0xFFFC0u, 0xC041, 0xC041);
    CHECK("XMS allocation refusal uses prior chain",
          run.rung && declined_before_stop(&run) && !run.partial_releases);
    run = startup(&machines[0], &sets[0], 1, 0, 64, 0xFFFC0u, 0xC041, 0xC041);
    CHECK("XMS lock refusal releases partial reservation",
          run.rung && declined_before_stop(&run) && run.partial_releases == 1);
    run = startup(&machines[0], &sets[0], 1, 1, 63, 0xFFFC0u, 0xC041, 0xC041);
    CHECK("short Device_Init grant declines before hardware access",
          run.xms_locked && run.count == 3 && run.events[0] == DOS_STOP &&
          run.events[1] == OFFER && run.events[2] == DEVICE_DECLINE);
    run = startup(&machines[0], &sets[0], 1, 1, 64, 0xFFFC1u, 0xC041, 0xC041);
    CHECK("Device_Init grant above limit declines before hardware access",
          run.count == 3 && run.events[2] == DEVICE_DECLINE);
    run = startup(&machines[0], &sets[0], 1, 1, 64, 0xFFFC0u, 0xC041, 0xC041);
    CHECK("DOS gate stays closed when Prepared is published", !run.dos_gate_open);
    CHECK("Prepared measures the grants separately",
          run.xms_locked && run.count == 3 && run.events[0] == DOS_STOP &&
          run.events[1] == OFFER && run.events[2] == PREPARED &&
          run.heap_pages == 64 && run.dma_pages == 12);
    run = startup(&machines[0], &sets[0], 1, 1, 64, 0xFFFC0u, 0xC041, 0xC081);
    CHECK("changed BAR refuses Prepared",
          run.events[2] == DEVICE_DECLINE && !run.heap_pages && !run.dma_pages);
}

int main(void)
{
    test_heap();
    test_dma();
    test_address_ranges();
    test_keep();
    test_rungs();
    test_startup();
    printf("enhpoolmodel: %u checks passed\n", checks);
    return 0;
}
