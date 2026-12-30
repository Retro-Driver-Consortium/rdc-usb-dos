/* Win386 pool sizing and DMA page placement (record 0010, section 19.3). */
#include "rdcuvpol.h"

#define PAGE_FIXED_ZERO 0x09UL
#define PAGE_CONTIG_ALIGN 0x06UL
#define MAX_PHYSICAL_PAGE 0x100000UL  /* _PageAllocate upper bound is exclusive. */
#define DMA_TAIL 0xFFFFU
#define DMA_KEPT 0x8000U

extern void __cdecl vmm_page_free(u32 handle);

static const struct {
    u32 heap_pages, dma_pages;
} ladder[] = {
    /* DOS's measured 3,840 KB capacity, as the starting input. */
    { 384, RDCU_POOL_DMA_PAGES },
    /* Candidate for the modeled bare single-xHCI start trace only. */
    { 112, 204 }
};

static int power_of_two(u32 n)
{
    return n && !(n & (n - 1));
}

/* Use the actual physical base. A candidate's last byte must remain in
 * the same boundary window, and the whole backing page run must fit.
 */
static int place(u16 *map, u32 total, u32 base, const RDCU_VPOOL_BLOCK *need)
{
    u32 page, next, phys, pages;
    if (!need->bytes || need->bytes > total * RDCU_PAGE_SIZE ||
        !power_of_two(need->alignment) ||
        (need->boundary && (!power_of_two(need->boundary) ||
                            need->bytes > need->boundary)))
        return -1;
    pages = (need->bytes + RDCU_PAGE_SIZE - 1) / RDCU_PAGE_SIZE;
    for (page = 0; page + pages <= total; page = next + 1) {
        next = page;
        phys = base + page * RDCU_PAGE_SIZE;
        if ((phys & (need->alignment - 1)) ||
            (need->boundary &&
             (phys & (need->boundary - 1)) > need->boundary - need->bytes))
            continue;
        for (; next < page + pages && !map[next]; ++next)
            ;
        if (next == page + pages) {
            map[page] = (u16)pages;
            for (next = page + 1; next < page + pages; ++next)
                map[next] = DMA_TAIL;
            return (int)page;
        }
    }
    return -1;
}

static void clear_map(RDCU_VXD_POOL *pool)
{
    unsigned i;
    for (i = 0; i < RDCU_POOL_DMA_PAGES; ++i)
        pool->map[i] = 0;
}

static int trace_fits(RDCU_VXD_POOL *pool, u32 base, u32 pages,
                      const RDCU_POOL_NEED *need)
{
    unsigned i;
    for (i = 0; i < need->dma_count; ++i)
        if (place(pool->map, pages, base, &need->dma[i]) < 0)
            break;
    clear_map(pool);
    return i == need->dma_count;
}

void rdcu_pool_close(RDCU_VXD_POOL *pool)
{
    if (pool->dma_handle && !pool->retained) {
        vmm_page_free(pool->dma_handle);
        pool->dma_handle = 0;
        pool->dma_linear = pool->dma_phys = pool->dma_pages = 0;
        clear_map(pool);
    }
    if (pool->heap_handle) {
        vmm_page_free(pool->heap_handle);
        pool->heap_handle = 0;
        pool->heap_linear = pool->heap_bytes = 0;
    }
}

/* Check a linear span without adding a size to an arbitrary VMM result. */
static int valid_span(u32 base, u32 count)
{
    return !(base & (RDCU_PAGE_SIZE - 1)) &&
           base <= 0xFFFFFFFFUL - (count * RDCU_PAGE_SIZE - 1);
}

int rdcu_pool_open(RDCU_VXD_POOL *pool, const RDCU_POOL_NEED *need)
{
    u32 heap, dma, ignored_phys, heap_linear, dma_linear, dma_phys;
    unsigned tier, block;
    u32 minimum_dma = 0;
    if (pool->heap_handle || pool->dma_handle || !need || !need->heap_peak ||
        !need->dma || !need->dma_count || need->dma_count > RDCU_POOL_MAX_BLOCKS)
        return 0;
    for (block = 0; block < need->dma_count; ++block) {
        u32 bytes = need->dma[block].bytes;
        if (!bytes || bytes > RDCU_POOL_DMA_PAGES * RDCU_PAGE_SIZE)
            return 0;
        minimum_dma += (bytes + RDCU_PAGE_SIZE - 1) / RDCU_PAGE_SIZE;
    }
    for (tier = 0; tier < ARRAY_SIZE(ladder); ++tier) {
        heap = ladder[tier].heap_pages;
        dma = ladder[tier].dma_pages;
        if (need->heap_peak > heap * RDCU_PAGE_SIZE || minimum_dma > dma)
            continue;
        pool->heap_handle = vmm_page_alloc(heap, 0, 0, PAGE_FIXED_ZERO,
                                          &ignored_phys, &heap_linear);
        if (!pool->heap_handle)
            continue;
        if (heap_linear && valid_span(heap_linear, heap)) {
            dma_phys = 0xFFFFFFFFUL;
            pool->dma_handle = vmm_page_alloc(dma, 0, MAX_PHYSICAL_PAGE,
                                             PAGE_FIXED_ZERO | PAGE_CONTIG_ALIGN,
                                             &dma_phys, &dma_linear);
            if (pool->dma_handle && dma_linear && valid_span(dma_linear, dma) &&
                valid_span(dma_phys, dma) && trace_fits(pool, dma_phys, dma, need)) {
                pool->heap_linear = heap_linear;
                pool->heap_bytes = heap * RDCU_PAGE_SIZE;
                pool->dma_linear = dma_linear;
                pool->dma_phys = dma_phys;
                pool->dma_pages = dma;
                return 1;
            }
        }
        rdcu_pool_close(pool);
    }
    return 0;
}

int rdcu_pool_adopt(RDCU_VXD_POOL *pool, u32 linear, u32 phys, u32 bytes)
{
    u32 pages = bytes / RDCU_PAGE_SIZE;

    if (pool->heap_handle || pool->dma_handle || !linear || !phys || !pages ||
        (bytes & (RDCU_PAGE_SIZE - 1)) || pages > RDCU_POOL_DMA_PAGES ||
        !valid_span(linear, pages) || !valid_span(phys, pages))
        return 0;
    pool->heap_handle = pool->dma_handle = 1;
    pool->dma_linear = linear;
    pool->dma_phys = phys;
    pool->dma_pages = pages;
    return 1;
}

/* A block at or above page first. */
static void *dma_from(RDCU_VXD_POOL *pool, u32 first, const RDCU_VPOOL_BLOCK *need, u32 *phys)
{
    int page;
    u32 i, offset;
    unsigned char *ptr;
    if (!pool->heap_handle || !pool->dma_handle)
        return NULL;
    page = place(pool->map + first, pool->dma_pages - first, pool->dma_phys + first * RDCU_PAGE_SIZE, need);
    if (page < 0)
        return NULL;
    page += (int)first;
    offset = (u32)page * RDCU_PAGE_SIZE;
    *phys = pool->dma_phys + offset;
    ptr = (unsigned char *)(pool->dma_linear + offset);
    for (i = 0; i < pool->map[page] * RDCU_PAGE_SIZE; ++i)
        ptr[i] = 0;
    return ptr;
}

void *rdcu_pool_dma(RDCU_VXD_POOL *pool, const RDCU_VPOOL_BLOCK *need, u32 *phys)
{
    return dma_from(pool, 0, need, phys);
}

void *rdcu_pool_dma_for(RDCU_VXD_POOL *pool, const RDCU_VPOOL_BLOCK *need, u32 *phys, int plugged)
{
    u32 share = pool->dma_pages > RDCU_POOL_OWN_PAGES ? pool->dma_pages - RDCU_POOL_OWN_PAGES
                                                      : RDCU_POOL_PLUG_SMALL;

    return dma_from(pool, plugged && share < pool->dma_pages ? pool->dma_pages - share : 0, need, phys);
}

static int allocation_head(const RDCU_VXD_POOL *pool, u32 phys)
{
    u32 offset = phys - pool->dma_phys, page = offset / RDCU_PAGE_SIZE;
    if (!pool->dma_handle || (offset & (RDCU_PAGE_SIZE - 1)) ||
        page >= pool->dma_pages || !pool->map[page] || pool->map[page] == DMA_TAIL)
        return -1;
    return (int)page;
}

int rdcu_pool_dma_drop(RDCU_VXD_POOL *pool, u32 phys)
{
    int page = allocation_head(pool, phys);
    unsigned pages;
    if (page < 0 || (pool->map[page] & DMA_KEPT))
        return 0;
    pages = pool->map[page] & ~DMA_KEPT;
    while (pages--)
        pool->map[page++] = 0;
    return 1;
}

int rdcu_pool_dma_keep(RDCU_VXD_POOL *pool, u32 phys)
{
    int page = allocation_head(pool, phys);
    if (page < 0)
        return 0;
    if (!(pool->map[page] & DMA_KEPT)) {
        pool->map[page] |= DMA_KEPT;
        ++pool->retained;
    }
    return 1;
}

unsigned rdcu_pool_dma_runs(const RDCU_VXD_POOL *pool, void *context, unsigned capacity,
                            void (*put)(void *, unsigned, u32, u32))
{
    unsigned count = 0;
    u32 page = 0;

    if (!pool->dma_handle)
        return 0;
    while (page < pool->dma_pages && count < capacity) {
        u32 first = page;

        if (pool->map[page]) {
            ++page;
            continue;
        }
        while (page < pool->dma_pages && !pool->map[page])
            ++page;
        put(context, count++, pool->dma_phys + first * RDCU_PAGE_SIZE,
            (page - first) * RDCU_PAGE_SIZE);
    }
    return count;
}
