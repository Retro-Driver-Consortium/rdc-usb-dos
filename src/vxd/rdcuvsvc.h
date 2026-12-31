/* Win386 polling host for the controller contract, record 0010, section 22. */
#ifndef RDCUVSVC_H
#define RDCUVSVC_H

#include "rdcuho.h"
#include "rdcuvexe.h"

struct rdcu_sync_request;

struct RdcuHost {
    volatile RDHO_BLOCK *offer;
    const volatile u32 *resident_generation;
    RDCU_U32 offer_generation, contain_generation, slot, row, bdf;
    volatile u32 cancel, gone;
    int stop_wait;
    RDCU_U32 fail_reason, kept;
    int dma_kept, kept_done, class_activity;
    int bme_off;                /* the core's last write of the Command register had bus mastering off */
    RDCU_U32 irq_mode;          /* as started */
    struct rdcu_sync_request *request;
    RDCU_SIZE client_bytes;
    RDCU_U32 client_timeout_ms;
    int fenced;
    volatile int lost;          /* the core failed a controller that may be dropped alone */
};

/* Work-stack entry after the arm. The caller owns the slot and
 * has checked the inventory and mapped the register window before entry. */
RDCU_STATUS rdcu_poll_start(RDCU_HOST *host, RDCU_CTL *ctl,
                           const RDCU_START *start);

/* The caller owns a validated pipe and an admitted host reference. The core
 * receives only resident request state and a bounce buffer in the DMA pool. */
RDCU_STATUS rdcu_sync_transfer(RDCU_HOST *host, RDCU_PIPE *pipe, void *caller,
                              RDCU_SIZE bytes, RDCU_U32 direction,
                              RDCU_U32 timeout_ms, RDCU_SIZE *actual);
#ifdef RDCU_POLL_CLASSES
int rdcu_poll_bind_classes(RDCU_HOST *host, RDCU_CTL *ctl);
/* rdcuvmsc.c: the storage glue's row for this controller's devices. */
int rdcu_vmsc_bind(RDCU_HOST *host, RDCU_CTL *ctl);
/* The live input host's deferred tick (src/win386/rdcuvinb.c). */
void rdcu_vinput_class_tick(void);
/* The classes' settings from the hand-over (rdcuvcls.c). */
void rdcu_cls_settings(void);
#endif
int rdcu_transfer_pin(const volatile RDHO_BLOCK *block, u32 generation);
void rdcu_transfer_finish(const volatile RDHO_BLOCK *block, u32 generation);
int rdcu_poll_client_ready(const RDCU_HOST *host);
int rdcu_poll_current(const RDCU_HOST *host);
/* The stop, record 0010, sections 22.1 and 22.3. */
#define RDCU_STOP_MS 10000UL
int rdcu_stop_open(volatile RDHO_BLOCK *block, u32 block_generation);
int rdcu_stop_track(RDCU_HOST *host, RDCU_CTL *ctl);
void rdcu_stop_started(const RDCU_HOST *host);
int rdcu_stop_pending(void);
int rdcu_stop_running(void);
int rdcu_stop_terminal(void);
void rdcu_stop_request(RDCU_STATUS why);
/* Record 0034, section 4.5: a controller no longer there; one that goes alone
   when it fails (gone, or added by the hot plug); a failed start of such a one;
   the worker's look before its pass. */
int rdcu_host_gone(const RDCU_HOST *host);
int rdcu_host_droppable(const RDCU_HOST *host);
void rdcu_stop_dropped(const RDCU_HOST *host);
void rdcu_stop_watch(void);
void rdcu_stop_poll(void);
void rdcu_stop_retain(RDCU_STATUS status);
void rdcu_stop_fatal(void);
/* The start, section 22.6. */
u32 rdcu_window_length(u32 type, u32 bytes);
RDCU_U32 rdcu_clock_resolution(void);
/* Intel port routing for an xHCI controller about to be started (rdcuvpsw.c). */
void rdcu_vpsw_bind(RDCU_HOST *host, RDCU_CTL *ctl);
int rdcu_vpsw_owed(const RDCU_HOST *host);
/* The offer's rows (rdcuvxd.c), taken at Device_Init. */
extern RDHO_TABLES rdcu_offered;

int rdcu_run_prepare(volatile RDHO_BLOCK *block, const volatile u32 *resident,
                     u32 dma_linear);
void rdcu_run_open(void);
/* an NVMe controller of a dock is taken: Windows has USB though no controller of
   it is started (record 0010, section 25) */
void rdcu_run_nvme(int taken);
void rdcu_run_starts(void);
/* The most isochronous queue the cores but xHCI's are given in Windows: EHCI
   sizes each pipe's ring by it, out of the 1,024 KB block every start of Windows
   has. The camera's queue (120 ms at most) is within it (record 0036, section
   13). The xHCI core is given DOS's: the sound holds 150 ms or more, and at full
   speed, a packet a frame, a ring of 128 ms has the sound refused. */
#define RDCU_VXD_ISO_QUEUE_MS 128UL

void *rdcu_run_dma(u32 bytes, u32 alignment, u32 boundary, u32 *phys, int plugged);
void rdcu_run_dma_free(void *p, u32 bytes);
unsigned rdcu_run_dma_runs(void *context, unsigned capacity,
                           void (*put)(void *, unsigned, u32, u32));
/* the controllers' memory not handed out, in pages */
u32 rdcu_run_dma_pages(void);
/* whether a 64 KB transfer buffer still fits in one piece */
int rdcu_run_dma_fits(void);
void rdcu_poll_exit(void);
void rdcu_sync_reap(RDCU_HOST *host);
RDCU_STATUS rdcu_sync_cancel(RDCU_HOST *host);
void rdcu_sync_kept(RDCU_HOST *host, const RDCU_XFER *xfer);

#endif
