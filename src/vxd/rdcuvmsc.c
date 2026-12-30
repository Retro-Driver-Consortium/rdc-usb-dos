/* rdcuvmsc.c - the storage side of the class binding in the enhanced mode VxD
   (design record 0046, section 9.8): the row of the storage glue
   (src/adapt/rdcumssg.c), the device numbers and places its slots are found by,
   and what the glue asks of its host for UAS. The DOS image's are in
   src/dos/rdcuclb.c and rdcustor.c. */
#include "rdcuvsvc.h"
#include "rdcuclcb.h"
#include "rdcucore.h"
#include "rdcumssg.h"
#include "rdcuclut.h"
#include "rdcuplac.h"
#include "rdcvtime.h"
#include "rdcvheap.h"
#include "rdcuvdsk.h"
#include "rdcuvprt.h"

/* the devices offered a storage interface and not yet gone; a device's number is
   its place here, 0xFF none */
#define MSC_DEVICES 64
static RDCU_DEV *msc_dev[MSC_DEVICES];

static int place_of(RDCU_DEV *dev, RDCU_U32 *port, RDCU_U32 *route)
{
    RDCU_U32 bdf;

    return rdcu_cls_dev_bdf(dev, &bdf) && rdcu_place(dev, bdf, port, route);
}

/* The storage device a slot's DevIndex names (RdcuMsSlDevice). */
RDCU_DEV *rdcu_storage_dev(unsigned index)
{
    return index < MSC_DEVICES ? msc_dev[index] : RDCU_NULL;
}

static RDCUCL_STATUS stor_attach(RDCU_HOST *host, RDCU_DEV *dev, const UCHAR *iface, const UCHAR *end)
{
    unsigned i, free = MSC_DEVICES;
    RDCUCL_STATUS status;

    for (i = 0; i < MSC_DEVICES; ++i) {
        if (msc_dev[i] == dev) break;
        if (msc_dev[i] == RDCU_NULL && free == MSC_DEVICES) free = i;
    }
    if (i < MSC_DEVICES) return MscAttach(host, dev, iface, end);
    /* without a number a disk of the device would have no place */
    if (free == MSC_DEVICES) return RDCUCL_E_NOMEM;
    msc_dev[free] = dev;
    status = MscAttach(host, dev, iface, end);
    if (status != RDCUCL_OK) msc_dev[free] = RDCU_NULL;
    return status;
}

static void stor_leaving(RDCU_DEV *dev)
{
    unsigned i;

    for (i = 0; i < MSC_DEVICES; ++i)
        if (msc_dev[i] == dev) msc_dev[i] = RDCU_NULL;
}

/* every mass storage interface, as the DOS image's */
static const RDCUCL_CB_ROW storage_row = {
    "storage", 0x08, RDCUCL_CB_ANY, stor_attach, stor_leaving, MscLeft, MscService, MscTick, TRUE
};

int rdcu_vmsc_bind(RDCU_HOST *host, RDCU_CTL *ctl)
{
    (void)host;
    (void)ctl;
    return RdcuClCbRegister(&storage_row) == RDCUCL_OK;
}

void *RdcuMsSlLock(void) { return (void *)rdcv_lock_reserved(); }
void RdcuMsSlUnlock(void *token) { rdcv_unlock_reserved((u32)token); }
void RdcuMsSlWake(void) { rdcv_wake(); }

UCHAR RdcuMsSlDevice(RDCUCL_HOST *host)
{
    RDCU_DEV *dev = host != NULL ? RdcuClChDev(host) : RDCU_NULL;
    unsigned i;

    for (i = 0; dev != RDCU_NULL && i < MSC_DEVICES; ++i)
        if (msc_dev[i] == dev) return (UCHAR)i;
    return 0xFF;
}

/* The place of a slot's device, whether or not the slot has a medium (record
   0010, section 24.4). Work stack. */
int rdcu_slot_place(int slot, RDCU_U32 *port, RDCU_U32 *route)
{
    SCSI_SLOT_INFO info;
    RDCU_DEV *dev;

    UsbScsiGetSlot(slot, &info);
    dev = info.DevIndex == 0xFF ? RDCU_NULL : rdcu_storage_dev(info.DevIndex);
    return dev != RDCU_NULL && place_of(dev, port, route);
}

/* Work stack, and no wait: the number is the one the slot's answer names. */
int rdcu_stor_place(int slot, RDCU_U32 generation, RDCU_U32 *port, RDCU_U32 *route)
{
    SCSI_SLOT_INFO info;

    UsbScsiGetSlot(slot, &info);
    if (!info.Present || info.MediaGen != generation)
        return 0;
    return rdcu_slot_place(slot, port, route);
}

/* A place that cannot be told is kept on Bulk-Only: every doubt is. A drive
   with no Bulk-Only alternate was not served over Bulk-Only there: it is
   another than the place's. */
int rdcu_uas_hold_bot(RDCU_DEV *dev, int hasBot)
{
    RDCU_U32 port, route;

    if (!hasBot)
        return 0;
    return !place_of(dev, &port, &route) || rdcu_vsto_hold_bot(port, route);
}

int rdcu_uas_bios_may_be(ULONG lo, ULONG hi)
{
    (void)lo;
    (void)hi;
    return 0;
}

/* As the DOS image's (src/dos/rdcuclb.c), over the VxD's heap and controller
   memory: before a binding the class's heap, the 64 KB command buffer and room
   for the disks, and the pages of the pipes (12 more with streams); after one,
   streams 2, a Bulk-Only drive's room left, its 64 KB transfer buffer in one
   piece. */
int rdcu_uas_pool_room(int streams)
{
    u32 heap = rdcv_stats.heap_size - rdcv_stats.heap_used;

    if (streams == 2)
        return heap >= 8 * 1024UL && rdcu_run_dma_pages() >= 17 && rdcu_run_dma_fits();
    return heap >= (36 + 65 + 8) * 1024UL && rdcu_run_dma_pages() >= 35 + 17 + (streams ? 12U : 0U);
}

/* A command's data, 64 KB at most: copied at once. */
void rdcu_uas_copy(void *dst, const void *src, ULONG bytes)
{
    RdcuClUtCopy(dst, src, bytes);
}

/* The glue's scan of a configuration yields in the DOS image when its work has
   run long; here it runs to its end, one configuration's descriptors. */
RDCU_U32 rdcu_lock_depth;
int rdcu_on_work_stack(void) { return 0; }
int rdcu_budget_spent(void) { return 0; }
void rdcu_park(RDCU_U32 not_before, void *ev)
{
    (void)not_before;
    (void)ev;
}
