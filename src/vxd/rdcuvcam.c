/* The camera part of the Windows 3.x enhanced mode driver (design records 0010,
   section 23, and 0036): the camera calls of the programming interface, on the
   video core and the camera code the DOS image has (rdcucamh.c, rdcucamg.c,
   rdcucamp.c). A frame is copied as the camera sent it; the program decodes it.

   What is this part's alone: the memory of the class core's blocks (whole
   pages, taken while a camera call runs and given back at the stream's stop),
   the free runs the admission weighs, the times queued ahead, and which
   machine started a stream. */
#include "rdcuvsvc.h"
#include "rdcvlib.h"
/* the core's codes of these two names; the interface's stand here */
#undef RDCU_E_IO
#undef RDCU_E_BUSY
#include "rdcuvpart.h"
#include "rdcucamh.h"


/* A block of this size or more is whole pages of Windows' memory, not the
   heap's: a stream's frames, the video core's buffers beside the transfers'
   DMA blocks, and their table. The heap is 1 MB, shared with every device. */
#define VCAM_BIG 4096UL
#define VCAM_HEAP_MOST 65536UL          /* a smaller one may still be the heap's */
/* Two streams of three frames, 29 buffers and a table each. */
#define VCAM_BLOCKS 72u
/* What the admission counts for those pages, taken at a stream's start: three
   640 x 480 YUY2 frames, 29 buffers of 64 KB and the small blocks. A start
   that Windows cannot serve is refused then. */
#define VCAM_CLASS_BYTES (8192UL * 1024)
/* The DMA range has at most 576 pages, so half as many free runs. */
#define VCAM_RUNS 288u
#define VCAM_POOL_KB 2304UL
/* The DMA memory the admission leaves for a device that arrives later. */
#define VCAM_DMA_KEEP (128UL * 1024)
/* The lateness of a pass admission assumes, the time-out's own 10 ms. A pass
   later than the queue loses pictures and the stream goes on. An xHCI states
   its own lead, 8 ms in one that schedules 7 frames ahead, which admission
   adds. */
#define VCAM_LATE_US 10000UL

static const struct rdcu_vpart_core *core;
static struct rdcu_cam_glue *glue;
static unsigned inside;                 /* nonzero while an entry of this part runs */
static void *big[VCAM_BLOCKS];
static unsigned long owner[WINUSB_MAX_CAMS];
static unsigned char orphan[WINUSB_MAX_CAMS];   /* its machine ended: still to be stopped */
static USHORT last_usbdev;
static struct rdcu_cam_run cam_heap[1], cam_pages[VCAM_RUNS];
static struct rdcu_cam_block cam_blocks[RDCU_CAM_XFER_MAX + RDCU_CAM_BLOCKS];
static const struct rdcu_cam_plan_scratch scratch = {
    cam_heap, cam_pages, 1, VCAM_RUNS, cam_blocks
};

/* The class memory's large blocks (rdcuclch.c, RDCU_CL_BIGMEM). A core gives a
   part pages only while the part's own entry runs, so any other caller keeps
   the heap, as without this part. */
void *rdcu_big_alloc(u32 size)
{
    unsigned i;

    if (size < VCAM_BIG || !inside)
        return RdcuSvcMemAlloc(size);
    for (i = 0; i < VCAM_BLOCKS; ++i)
        if (!big[i])
            return big[i] = core->alloc(size);
    return size < VCAM_HEAP_MOST ? RdcuSvcMemAlloc(size) : NULL;
}

void rdcu_big_free(void *p)
{
    unsigned i;

    if (!p)
        return;
    for (i = 0; i < VCAM_BLOCKS; ++i)
        if (big[i] == p) {
            big[i] = NULL;
            core->free(p);
            return;
        }
    RdcuSvcMemFree(p);
}

static ULONG cam_clock(void)
{
    return core->now_ms();
}

static int cam_on_work(void)
{
    return rdcv_on_work_stack();
}

static int cam_fenced(void)
{
    return rdcu_stop_pending();
}

/* The isochronous queue the cores were started with. */
static ULONG cam_queue_ms(void)
{
    ULONG ms = rdcu_offered.settings.entries[RDCU_SET_ISO_QUEUE_MS].value;

    return ms > RDCU_VXD_ISO_QUEUE_MS ? RDCU_VXD_ISO_QUEUE_MS : ms;
}

/* Windows has no view of the USB tree here: a number of its own for each
   camera that arrives. */
static USHORT cam_usbdev(const RDCU_HOST *host, const RDCU_DEV *dev)
{
    (void)host;
    (void)dev;
    if (!++last_usbdev)
        ++last_usbdev;
    return last_usbdev;
}

static int cam_hc(RDCU_HOST *host)
{
    unsigned i;

    /* the offered row's type: 0 UHCI, 1 OHCI, 2 EHCI, 3 xHCI, as RDCU_CAM_HC_* */
    for (i = 0; i < RDHO_PCI_MAX; ++i)
        if (rdcu_offered.pci[i].bdf == host->bdf)
            return rdcu_offered.pci[i].type;
    return RDCU_CAM_HC_UHCI;
}

static unsigned cam_runs(int pages, void *runs, unsigned capacity,
                         void (*put)(void *, unsigned, ULONG, ULONG))
{
    if (!capacity)
        return 0;
    if (pages)
        return rdcu_run_dma_runs(runs, capacity, put);
    put(runs, 0, 0x10000UL, VCAM_CLASS_BYTES);
    return 1;
}

static unsigned cam_entries(void)
{
    unsigned i, n = 0;

    for (i = 0; i < VCAM_BLOCKS; ++i)
        n += !big[i];
    return n;
}

static void cam_log(int reason, ULONG value, ULONG granted_ms)
{
    (void)value;
    (void)granted_ms;
    if (reason == RDCU_CAM_NOTICE_GRANT || reason == RDCU_CAM_NOTICE_TIME)
        core->log("camera: this picture size needs more time ahead than USB gives here\n");
    else if (reason == RDCU_CAM_NOTICE_IDLE)
        core->log("camera: no program read the picture, the camera is stopped\n");
    else
        core->log("camera: not enough memory for this picture size\n");
}

static void cam_run_put(void *context, unsigned i, ULONG base, ULONG bytes)
{
    struct rdcu_cam_run *run = (struct rdcu_cam_run *)context + i;

    run->base = base;
    run->bytes = bytes;
}

/* What a stream's blocks left is still a run for a device that arrives. */
static int cam_spare(void)
{
    unsigned n = rdcu_run_dma_runs(cam_pages, VCAM_RUNS, cam_run_put), i;

    for (i = 0; i < n; ++i)
        if (cam_pages[i].bytes >= VCAM_DMA_KEEP)
            return 1;
    return 0;
}

/* The block holds less than DOS's pool, so the queue is the longest of these
   that fits. */
static const unsigned short cam_times[] = { RDCU_CAM_QUEUE_MS, 96, 64, 48, 32, 24, 20, 16, 0 };
static const struct rdcu_cam_queues queues = {
    VCAM_LATE_US, cam_times, cam_spare, VCAM_DMA_KEEP / 4096
};

static const struct rdcu_camh_ops host_ops = {
    cam_clock, cam_on_work, cam_fenced, cam_queue_ms, cam_usbdev, cam_hc,
    cam_runs, cam_entries, cam_log, &queues
};

static int part_start(void)
{
    if (rdcu_offered.settings.ownership & RDHO_SW_NOCAM)
        return 1;
    glue = rdcu_camh_register(&host_ops, &scratch, VCAM_POOL_KB, VCAM_POOL_KB);
    return glue ? 0 : 1;
}

static unsigned short part_call(struct rdcu_apireq *r, void *buf, const struct rdcu_vcaller *c)
{
    unsigned short rc;

    ++inside;
    rc = rdcu_cam_call(glue, r, buf);
    --inside;
    if (r->arg0 < WINUSB_MAX_CAMS) {
        if (r->fn == RDCU_FN_CAM_START && rc == RDCU_E_OK) {
            owner[r->arg0] = c->vm;
            orphan[r->arg0] = 0;
        } else if (r->fn == RDCU_FN_CAM_STOP && rc == RDCU_E_OK) {
            owner[r->arg0] = 0;
            orphan[r->arg0] = 0;
        }
    }
    return rc;
}

/* The stream of an ended machine, until a stop is taken or the camera is gone. */
static void stop_orphans(void)
{
    struct rdcu_apireq r;
    unsigned char *at = (unsigned char *)&r;
    unsigned short rc;
    unsigned i, j;

    for (i = 0; i < WINUSB_MAX_CAMS; ++i) {
        if (!orphan[i])
            continue;
        for (j = 0; j < sizeof(r); ++j)
            at[j] = 0;
        r.fn = RDCU_FN_CAM_STOP;
        r.arg0 = i;
        rc = rdcu_cam_call(glue, &r, NULL);
        if (rc == RDCU_E_OK || rc == RDCU_E_NODEV)
            orphan[i] = 0;
    }
}

static void part_vm_gone(unsigned long vm)
{
    unsigned i;

    for (i = 0; i < WINUSB_MAX_CAMS; ++i)
        if (owner[i] == vm) {
            owner[i] = 0;
            orphan[i] = 1;
        }
    ++inside;
    stop_orphans();
    --inside;
}

static void part_service(unsigned long now_ms)
{
    (void)now_ms;
    ++inside;
    stop_orphans();
    rdcu_camh_service(0);
    --inside;
}

/* Windows ends: the streams are stopped and the video core detached, so that
   it holds no page when the core takes the part's pages back. */
static void part_stop(int fatal)
{
    if (fatal)
        return;
    ++inside;
    rdcu_camh_close();
    --inside;
}

static const struct rdcu_vpart part = {
    sizeof(struct rdcu_vpart), RDCU_VPART_ABI, RDCU_VPART_CAMERA,
    RDCU_FN_CAM_DEVS, RDCU_FN_CAM_FRAME, 0,
    part_start, part_call, part_service, part_vm_gone, part_stop
};

const struct rdcu_vpart *rdcu_vcam_part(const struct rdcu_vpart_core *services)
{
    if (!services || services->size < sizeof(*services) || services->abi != RDCU_VPART_ABI)
        return NULL;
    core = services;
    return &part;
}
