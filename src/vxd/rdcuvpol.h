/* Pool reservations for the Win386 host. */
#ifndef RDCUVPOL_H
#define RDCUVPOL_H
#include "rdcvlib.h"

#define RDCU_PAGE_SIZE 4096UL
#define RDCU_POOL_DMA_PAGES 576
#define RDCU_POOL_MAX_BLOCKS 64
/* The hot plug's controllers place their DMA memory in the end of the block
   alone (record 0034, section 4.5), so that the computer's own have the rest
   whole: the first 1 MB where the block is larger; of a block of 1 MB the hot
   plug's have the last 120 pages, their rings' 102 and a little to work in. */
#define RDCU_POOL_OWN_PAGES 256
#define RDCU_POOL_PLUG_SMALL 120

typedef struct {
    u32 bytes, alignment, boundary;
} RDCU_VPOOL_BLOCK;

typedef struct {
    u32 heap_peak;
    unsigned dma_count;
    const RDCU_VPOOL_BLOCK *dma;
} RDCU_POOL_NEED;

typedef struct {
    u32 heap_handle, heap_linear, heap_bytes;
    u32 dma_handle, dma_linear, dma_phys, dma_pages;
    unsigned retained;
    u16 map[RDCU_POOL_DMA_PAGES];
} RDCU_VXD_POOL;

/* The trace must cover the admitted set's live peak. Acquire only at
 * Device_Init. The caller owns the independently measured heap trace.
 */
int rdcu_pool_open(RDCU_VXD_POOL *pool, const RDCU_POOL_NEED *need);
/* The locked range DOS lends (record 0010, section 22.5). It stays DOS's: the
 * pool is never closed. */
int rdcu_pool_adopt(RDCU_VXD_POOL *pool, u32 linear, u32 phys, u32 bytes);
/* Call after clients drain and DMA is fenced or marked retained. */
void rdcu_pool_close(RDCU_VXD_POOL *pool);
void *rdcu_pool_dma(RDCU_VXD_POOL *pool, const RDCU_VPOOL_BLOCK *need, u32 *phys);
/* rdcu_pool_dma for a controller, a plugged one's in the block's end alone. */
void *rdcu_pool_dma_for(RDCU_VXD_POOL *pool, const RDCU_VPOOL_BLOCK *need, u32 *phys, int plugged);
int rdcu_pool_dma_drop(RDCU_VXD_POOL *pool, u32 phys);
int rdcu_pool_dma_keep(RDCU_VXD_POOL *pool, u32 phys);

/* The free runs of the DMA range, lowest first, at most capacity of them, each
 * given to put by its physical address; how many. */
unsigned rdcu_pool_dma_runs(const RDCU_VXD_POOL *pool, void *context, unsigned capacity,
                            void (*put)(void *, unsigned, u32, u32));

#endif
