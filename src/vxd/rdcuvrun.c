/* The start of the enhanced mode host, record 0010, section 22.6. */
#include "rdcuvsvc.h"
#include "rdcuvrow.h"
#include "rdcuvirq.h"
#include "rdcuvpol.h"
#include "rdcvtime.h"
#include "rdcvcpu.h"
#ifdef RDCU_TEST_HOLD
#include "rdcuvexe.h"
#endif

typedef struct {
    RDCU_HOST host;
    RDCU_PCI_ID id;
    RDCU_WINDOW window;
    RDCU_U32 command;
    u32 type;
    int used, tried;
} RUN_SLOT;

/* EHCI before its companions, as the DOS host starts them (rdcuhcc.c). */
static const u8 start_order[4] = { 2, 0, 1, 3 };

static RUN_SLOT slots[RDCU_VXD_CONTROLLERS];
static RDCU_VXD_POOL pool;
static RDCU_SETTING settings[RDCU_SET_COUNT];
/* the same with the isochronous queue held down, for every core but xHCI's */
static RDCU_SETTING settings_held[RDCU_SET_COUNT];
static unsigned slot_count;
static volatile RDHO_BLOCK *run_block;
static u32 run_generation;
static int nvme_taken;
static int open;

/* Device_Init, with the windows mapped and the heap in place. */
int rdcu_run_prepare(volatile RDHO_BLOCK *block, const volatile u32 *resident,
                     u32 dma_linear)
{
    unsigned order, i;

    if (!resident || !rdcu_pool_adopt(&pool, dma_linear, block->dma_phys, block->dma_bytes))
        return 0;
    for (i = 0; i < RDCU_SET_COUNT; ++i) {
        settings[i].Id = rdcu_offered.settings.entries[i].id;
        settings[i].Value = rdcu_offered.settings.entries[i].value;
        settings[i].State = RDCU_SET_FOUND;
    }
    for (i = 0; i < RDCU_SET_COUNT; ++i)
        settings_held[i] = settings[i];
    if (settings_held[RDCU_SET_ISO_QUEUE_MS].Value > RDCU_VXD_ISO_QUEUE_MS)
        settings_held[RDCU_SET_ISO_QUEUE_MS].Value = RDCU_VXD_ISO_QUEUE_MS;
#ifdef RDCU_TEST_HOLD
    rdcu_hold_figure("RDSET AT", (u32)settings);        /* the table each core is started with */
#endif
    slot_count = 0;
    run_block = block;
    run_generation = block->header.generation;
    nvme_taken = 0;
    /* the computer's own first, so that a dock's takes what memory is left */
    for (order = 0; order < 8; ++order)
        for (i = 0; i < block->header.pci_count; ++i) {
            const RDHO_PCI *row = &rdcu_offered.pci[i];
            RUN_SLOT *slot;
            u32 phys = row->bar[0] & ~15UL, length;

            if (row->type != start_order[order & 3] || (row->reserved[1] & RDHO_ROW_PLUGGED) != order >> 2 ||
                (row->reserved[1] & RDCU_ROW_NOMEM) ||
                (row->disposition != RDHO_RELEASED && row->disposition != RDHO_CANDIDATE))
                continue;
            if (slot_count == RDCU_VXD_CONTROLLERS)
                return 0;
            slot = &slots[slot_count];
            slot->type = row->type;
            slot->id.Vendor = row->vendor;
            slot->id.Device = row->device;
            slot->id.Class = RDHO_PCI_CLASS(row->type);
            slot->id.Revision = row->revision;
            slot->command = rdcv_pci_read(row->bdf >> 8, (row->bdf >> 3) & 31,
                                          row->bdf & 7, 4, 2);
            if (row->type == 0) {
                slot->window.Kind = RDCU_WINDOW_IO;
                slot->window.Port = row->bar[4] & ~3UL;
                slot->window.Length = 32;
            } else {
                for (length = 0x10000UL; length && !rdcv_map(phys, length); length >>= 1)
                    ;
                if (length < 256) {
                    if ((row->reserved[1] & RDHO_ROW_PLUGGED) || rdcu_row_absent(row))
                        continue;
                    return 0;
                }
                slot->window.Kind = RDCU_WINDOW_MEMORY;
                slot->window.Base = rdcv_map(phys, length);
                slot->window.Length = length;
            }
            slot->host.offer = block;
            slot->host.resident_generation = resident;
            slot->host.offer_generation = block->header.generation;
            slot->host.slot = slot_count;
            slot->host.row = i;
            slot->host.bdf = row->bdf;
            slot->used = 1;
            ++slot_count;
#ifdef RDCU_TEST_HOLD
            /* Where the registers are mapped, so that the reading can ask the PC's page tables. */
            if (row->type) {
                rdcu_hold_figure("RDWIN AT", (u32)slot->window.Base);
                rdcu_hold_figure("RDWIN OF", phys);
                rdcu_hold_figure("RDWIN LEN", slot->window.Length);
            }
#endif
        }
    (void)rdcu_irq_plan(block);
    return 1;
}

void rdcu_run_nvme(int taken)
{
    nvme_taken = taken;
}

/* Init_Complete. Global events work from here on. */
void rdcu_run_open(void)
{
    volatile RDHO_BLOCK *block = run_block;
    unsigned i;

    if ((!slot_count && !nvme_taken) || open || !block)
        return;
    if (rdcv_arm() != RDCV_OK) {
        block->result.phase = RDHO_DECLINED;
        return;
    }
    for (i = 0; i < slot_count; ++i)
        slots[i].host.contain_generation = rdcv_contain_generation();
    if (!rdcu_stop_open(block, run_generation)) {
        (void)rdcv_stop();
        block->result.phase = RDHO_DECLINED;
        return;
    }
    block->result.phase = RDHO_RUNNING;
    open = 1;
    rdcv_deferred_ready(1);
    rdcu_exec_wake(0);
    rdcv_log("USB running in Windows\n");
}

/* Work stack. One pass starts the controllers in order; a start can park. */
void rdcu_run_starts(void)
{
    unsigned i;

    for (i = 0; open && i < slot_count && !rdcu_stop_pending(); ++i) {
        RUN_SLOT *slot = &slots[i];
        RDCU_START start = {0};
        RDCU_CTL *ctl = NULL;
        RDCU_STATUS status;

        if (slot->tried)
            continue;
        slot->tried = 1;
        if (rdcu_host_gone(&slot->host) && rdcu_host_droppable(&slot->host))
            continue;           /* pulled since the offer: never touched */
        status = RdcuCtlCreate(&slot->host, &slot->id, &ctl);
        if (status != RDCU_OK) {
            /* Nothing was touched. The row stays as DOS left it, but DOS
               could not tell it from a lost one, so USB ends here. */
            rdcv_log("USB controller could not be created\n");
            if (rdcu_host_droppable(&slot->host))
                continue;
            rdcu_stop_request(status);
            return;
        }
        if (slot->type == 3)
            rdcu_vpsw_bind(&slot->host, ctl);
        start.Version = RDCU_CONTRACT_VERSION;
        start.Size = sizeof(start);
        start.Id = slot->id;
        start.Windows[0] = slot->window;
        /* slot type 3: xHCI, which is given the queue DOS had */
        start.Settings = slot->type == 3 ? settings : settings_held;
        start.SettingCount = RDCU_SET_COUNT;
        start.SettingsVersion = RDCU_SET_TABLE_VERSION;
        start.IrqMode = RDCU_IRQ_NONE;
        start.ClockResolutionMs = rdcu_clock_resolution();
        start.TickMs = 1;
        start.Caps = RDCU_CAP_SEGMENT_BOUNDED;
        /* DOS leaves Bus Master Enable clear. The xHCI core sets it after
           its reset, on this grant (core record 0108). The others set it
           themselves. */
        if (slot->type == 3)
            start.Caps |= RDCU_CAP_XHCI_RESTORE_BME;
        start.PciCommand = slot->command;
        start.PciCommandValid = slot->command != 0xFFFFUL;
        status = rdcu_poll_start(&slot->host, ctl, &start);
        if (status != RDCU_OK) {
            rdcv_log("USB controller did not start\n");
            if (rdcu_host_droppable(&slot->host))
                continue;
            rdcu_stop_request(status);
            return;
        }
        rdcv_log("USB controller started\n");
    }
}

void *rdcu_run_dma(u32 bytes, u32 alignment, u32 boundary, u32 *phys, int plugged)
{
    RDCU_VPOOL_BLOCK need;
    void *p;

    need.bytes = bytes;
    need.alignment = alignment;
    need.boundary = boundary;
    p = rdcu_pool_dma_for(&pool, &need, phys, plugged);
    if (!p)
        rdcv_log("USB memory for the controllers ran out\n");
    return p;
}

unsigned rdcu_run_dma_runs(void *context, unsigned capacity,
                           void (*put)(void *, unsigned, u32, u32))
{
    return rdcu_pool_dma_runs(&pool, context, capacity, put);
}

int rdcu_run_dma_fits(void)
{
    RDCU_VPOOL_BLOCK need;
    u32 phys;
    void *p;

    /* a transfer buffer as the class adapter asks for it */
    need.bytes = 0x10000UL;
    need.alignment = RDCU_PAGE_SIZE;
    need.boundary = 0x10000UL;
    p = rdcu_pool_dma(&pool, &need, &phys);
    if (p)
        (void)rdcu_pool_dma_drop(&pool, phys);
    return p != 0;
}

u32 rdcu_run_dma_pages(void)
{
    u32 i, n = 0;

    for (i = 0; i < pool.dma_pages; ++i)
        if (!pool.map[i])
            ++n;
    return n;
}

void rdcu_run_dma_free(void *p, u32 bytes)
{
    (void)bytes;
    if (p)
        (void)rdcu_pool_dma_drop(&pool, (u32)p - pool.dma_linear + pool.dma_phys);
}
