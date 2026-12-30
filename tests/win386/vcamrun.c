/* A camera's stream in Windows 3.x enhanced mode, on host (design record 0036,
 * section 13): the camera part (src/vxd/rdcuvcam.c), the camera code, the
 * pinned video core and the part's DMA page allocator, over a model of the
 * layer below with the 1,024 KB block, the heap, a controller's ring and a
 * clock whose passes come at any pace. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rdcuvcam.c"
#include "rdcuclcb.h"
#include "rdcuvpol.h"
#include "rdcuvprt.h"
#include "rdcuclac.h"

#define CHECK(cond) do { \
    if (!(cond)) { \
        printf("FAIL line %d (%s): %s\n", __LINE__, scene, #cond); \
        ++failures; \
    } \
} while (0)

#define PAYLOAD_BY_SIZE 0UL
#define XQ 64

static int failures;
static const char *scene = "";

/* -------------------------------------------------------------- the model */

static RDCU_VXD_POOL dma_pool;
static ULONG heap_used, heap_most, heap_start, pages_out, dma_out;
static ULONG now_us;
static ULONG hc_type;                   /* RDCU_CAM_HC_* */
static ULONG cam_speed, camera_payload; /* PAYLOAD_BY_SIZE: what each size needs */

RDHO_TABLES rdcu_offered;

int rdcv_on_work_stack(void) { return 1; }
int rdcu_stop_pending(void) { return 0; }
void __cdecl vmm_page_free(u32 handle)
{
    --pages_out;
    free((void *)handle);
}
u32 __cdecl vmm_page_alloc(u32 pages, u32 min, u32 max, u32 flags, u32 *phys, u32 *lin)
{
    void *p = calloc(pages, 4096);
    (void)min; (void)max; (void)flags;
    if (!p) return 0;
    ++pages_out;
    *phys = 0;
    *lin = (u32)p;
    return (u32)p;
}

static void *heap_take_(ULONG size)
{
    ULONG *p;
    if (heap_used + size + 16 > heap_most) return NULL;
    p = (ULONG *)calloc(1, size + 16);
    if (!p) return NULL;
    p[0] = size + 16;
    heap_used += size + 16;
    return p + 4;
}

void *RdcuSvcMemAlloc(RDCU_SIZE size) { return heap_take_(size); }

void RdcuSvcMemFree(void *m)
{
    ULONG *p = (ULONG *)m - 4;
    if (!m) return;
    heap_used -= p[0];
    free(p);
}

static void *dma_take(ULONG bytes, ULONG boundary)
{
    RDCU_VPOOL_BLOCK need;
    u32 phys;
    void *p;
    need.bytes = bytes;
    need.alignment = 4096;
    need.boundary = boundary;
    p = rdcu_pool_dma(&dma_pool, &need, &phys);
    if (p) dma_out += (bytes + 4095) & ~4095UL;
    return p;
}

static void dma_give(void *p, ULONG bytes)
{
    if (!p) return;
    CHECK(rdcu_pool_dma_drop(&dma_pool, 0x01000000UL + (u32)((u32)p - dma_pool.dma_linear)));
    dma_out -= (bytes + 4095) & ~4095UL;
}

unsigned rdcu_run_dma_runs(void *context, unsigned capacity,
                           void (*put)(void *, unsigned, u32, u32))
{
    return rdcu_pool_dma_runs(&dma_pool, context, capacity, put);
}

/* The rest the parts' table (src/vxd/rdcuvpart.c) takes: its pages and its
   bounds on them are the driver's own. */
u32 rdcv_ms(void) { return now_us / 1000; }
void rdcv_log(const char *line) { (void)line; }
void __cdecl rdcu_vmm_lin_unlock(u32 page, u32 pages) { (void)page; (void)pages; }
RDCU_UPTR __cdecl rdcu_vmm_dos_base(void) { return (RDCU_UPTR)-1; }

/* ------------------------------------------------------------- the camera */

struct size { USHORT w, h; ULONG bytes; };
static const struct size sizes[] = { { 160, 120, 38400UL }, { 320, 240, 153600UL },
                                     { 640, 480, 614400UL } };
#define NSIZES 3
static const USHORT high_alts[] = { 0x0080, 0x0200, 0x0400, 0x0B00, 0x0C00, 0x13FC, 0x1400 };
static const USHORT full_alts[] = { 128, 256, 512, 768, 1023 };
#define FRAME_US 200000UL               /* 5 pictures a second, which every bus here carries */
#define FRAME_100NS (FRAME_US * 10)

static UCHAR config[1024];
static unsigned camera_rates = 1;
static unsigned camera_interval = 1;   /* the endpoints' bInterval */
static int usual_ring;                /* EHCI: no deep ring to be had */
static ULONG queue_setting = 320;     /* RdcUsbIsoQueueMs */
static int select0_fail;              /* alternate 0 asked and not had */
static ULONG config_len;
static UCHAR probe[48];

static ULONG alt_bytes(USHORT mp) { return (ULONG)(mp & 0x7FF) * (1 + ((mp >> 11) & 3)); }

static UCHAR *put_desc(ULONG size, ULONG type)
{
    UCHAR *d = config + config_len;
    memset(d, 0, size);
    d[0] = (UCHAR)size;
    d[1] = (UCHAR)type;
    config_len += size;
    return d;
}

static void put32(UCHAR *d, ULONG v)
{
    d[0] = (UCHAR)v; d[1] = (UCHAR)(v >> 8); d[2] = (UCHAR)(v >> 16); d[3] = (UCHAR)(v >> 24);
}

static void camera_build(void)
{
    const USHORT *alts = cam_speed == RDCU_SPEED_HIGH ? high_alts : full_alts;
    unsigned nalts = cam_speed == RDCU_SPEED_HIGH ? 7 : 5, i;
    UCHAR *d, *head;
    ULONG start;

    config_len = 0;
    put_desc(9, 2);
    d = put_desc(9, 4); d[5] = 0x0E; d[6] = 1;
    d = put_desc(13, 0x24); d[2] = 1; d[3] = 0x00; d[4] = 0x01; d[11] = 1; d[12] = 1;
    d = put_desc(9, 4); d[2] = 1; d[5] = 0x0E; d[6] = 2;
    start = config_len;
    head = put_desc(14, 0x24); head[2] = 1; head[3] = 1; head[6] = 0x81; head[12] = 1;
    d = put_desc(27, 0x24); d[2] = 4; d[3] = 1; d[4] = NSIZES;
    memcpy(d + 5, "YUY2\0\0\x10\0\x80\0\0\xAA\0\x38\x9B\x71", 16);
    d[21] = 16;
    for (i = 0; i < NSIZES; ++i) {
        d = put_desc(26 + 4 * camera_rates, 0x24); d[2] = 5; d[3] = (UCHAR)(i + 1);
        d[5] = (UCHAR)sizes[i].w; d[6] = (UCHAR)(sizes[i].w >> 8);
        d[7] = (UCHAR)sizes[i].h; d[8] = (UCHAR)(sizes[i].h >> 8);
        put32(d + 17, sizes[i].bytes);
        put32(d + 21, FRAME_100NS);
        d[25] = (UCHAR)camera_rates;
        put32(d + 26, FRAME_100NS);
        if (camera_rates > 1) put32(d + 30, 2 * FRAME_100NS);
    }
    head[4] = (UCHAR)(config_len - start);
    head[5] = (UCHAR)((config_len - start) >> 8);
    for (i = 0; i < nalts; ++i) {
        d = put_desc(9, 4); d[2] = 1; d[3] = (UCHAR)(i + 1); d[4] = 1; d[5] = 0x0E; d[6] = 2;
        d = put_desc(7, 5); d[2] = 0x81; d[3] = 5;
        d[4] = (UCHAR)alts[i]; d[5] = (UCHAR)(alts[i] >> 8); d[6] = (UCHAR)camera_interval;
    }
    config[2] = (UCHAR)config_len;
    config[3] = (UCHAR)(config_len >> 8);
}

/* What the camera asks of a service interval for a size. */
static ULONG payload_for(unsigned size)
{
    const USHORT *alts = cam_speed == RDCU_SPEED_HIGH ? high_alts : full_alts;
    unsigned nalts = cam_speed == RDCU_SPEED_HIGH ? 7 : 5, i;
    ULONG packets = FRAME_US / (cam_speed == RDCU_SPEED_HIGH ? 125 : 1000);

    if (camera_payload != PAYLOAD_BY_SIZE) return camera_payload;
    for (i = 0; i < nalts; ++i)
        if ((alt_bytes(alts[i]) - 2) * packets >= sizes[size].bytes) break;
    return alt_bytes(alts[i < nalts ? i : nalts - 1]);
}

/* -------------------------------------------------------- the layer below */

struct RdcuClDev { int d; };
struct RdcuClPipe {
    ULONG alt_bytes, service_us, slots, max, packets_cap, grant, outstanding, next_us;
    void *bounce[XQ];
    void *table, *self;
    int open;
};
static struct { RDCUCL_XFER *x; ULONG start_us; int used; } queue[XQ];
static struct RdcuClDev device;
static unsigned probes;          /* SET_CUR requests to the camera */
static unsigned asked;           /* the size the last start asked */
static int close_busy;          /* closes a reset's gate still refuses */
static struct RdcuClPipe pipe_;
static void *ring_pages[64];
static unsigned ring_count;
static void *ring_heap;
static ULONG sel_grant, sel_alt_bytes, submit_refused, dry_gaps;

RDCUCL_STATUS RdcuClDevInfo(RDCUCL_DEV *dev, RDCUCL_DEV_INFO *info)
{
    (void)dev;
    memset(info, 0, sizeof(*info));
    info->Speed = cam_speed;
    info->Config = config;
    info->ConfigLength = config_len;
    info->InterfaceCount = 2;
    info->InterfaceMask[0] = 3;
    return RDCUCL_OK;
}

RDCU_STATUS RdcuDevInfo(RDCU_DEV *dev, RDCU_DEV_INFO *info)
{
    (void)dev;
    memset(info, 0, sizeof(*info));
    info->Speed = cam_speed;
    info->Config = config;
    info->ConfigLength = config_len;
    info->MaxTransfer = 0x10000UL;
    return RDCU_OK;
}

RDCUCL_STATUS RdcuClDevControl(RDCUCL_DEV *dev, const UCHAR *setup, PVOID buffer, ULONG length,
                               ULONG timeout_ms, ULONG *bytes)
{
    UCHAR *b = (UCHAR *)buffer;
    (void)dev; (void)timeout_ms;
    if (setup[1] == 0x01) {             /* SET_CUR */
        ++probes;
        memcpy(probe, b, length);
    } else {
        memset(b, 0, length);
        if (setup[1] == 0x81) {         /* GET_CUR: the camera's choice */
            memcpy(b, probe, length);
            put32(b + 18, sizes[probe[3] - 1].bytes);
            put32(b + 22, payload_for(probe[3] - 1));
        }
    }
    if (bytes) *bytes = length;
    return RDCUCL_OK;
}

RDCUCL_STATUS RdcuClDevQuery(RDCUCL_DEV *dev, ULONG name, ULONG *value)
{
    (void)dev;
    if (name != RDCUCL_Q_MAX_TRANSFER) return RDCUCL_E_NOT_SUPPLIED;
    *value = 0x10000UL;
    return RDCUCL_OK;
}

static void ring_drop(void)
{
    while (ring_count) dma_give(ring_pages[--ring_count], 4096);
    RdcuSvcMemFree(ring_heap);
    ring_heap = NULL;
}

/* The controller core's blocks at the alternate's selection: EHCI's ring by
   the setting, deep only where 50 more pages are free; xHCI's ring. */
RDCUCL_STATUS RdcuClIfSelect(RDCUCL_DEV *dev, ULONG iface, ULONG alt)
{
    const USHORT *alts = cam_speed == RDCU_SPEED_HIGH ? high_alts : full_alts;
    ULONG setting = rdcu_offered.settings.entries[RDCU_SET_ISO_QUEUE_MS].value;
    ULONG packets, pages, i;
    void *spare[64 + 50];

    (void)dev; (void)iface;
    ring_drop();
    if (!alt && select0_fail) {
        --select0_fail;
        return RDCUCL_E_NOMEM;
    }
    if (!alt) return RDCUCL_OK;
    sel_alt_bytes = alt_bytes(alts[alt - 1]);
    sel_grant = 1024;
    if (hc_type == RDCU_CAM_HC_EHCI && cam_speed == RDCU_SPEED_HIGH) {
        packets = setting * 8 + 8 > 2048 ? 2048 : setting * 8 + 8;
        if (packets < 128) packets = 128;           /* the core's usual ring at least */
        pages = (packets + 31) / 32;
        for (i = 0; i < pages + 50; ++i)
            if (!(spare[i] = dma_take(4096, 0))) break;
        sel_grant = i == pages + 50 && !usual_ring ? packets : 128;
        while (i) dma_give(spare[--i], 4096);
        /* the usual ring's descriptors come from the core's own pool, which may
           have to grow by four pages */
        if (sel_grant == 128) pages = 128 / 32;
        for (; ring_count < pages; ++ring_count)
            if (!(ring_pages[ring_count] = dma_take(4096, 0))) return RDCUCL_E_NOMEM;
        ring_heap = RdcuSvcMemAlloc(256 + sel_grant * 8);
    } else if (hc_type == RDCU_CAM_HC_XHCI) {
        for (; ring_count < 10; ++ring_count)
            if (!(ring_pages[ring_count] = dma_take(4096, 0))) return RDCUCL_E_NOMEM;
        ring_heap = RdcuSvcMemAlloc(75088UL);
    }
    return RDCUCL_OK;
}

static ULONG boundary_of(ULONG size)
{
    ULONG b = 4096;
    while (b < size) b <<= 1;
    return b;
}

RDCUCL_STATUS RdcuClPipeOpen(RDCUCL_DEV *dev, const UCHAR *ep, const RDCUCL_PIPE_CAPS *caps,
                             RDCUCL_PIPE **out)
{
    struct RdcuClPipe *p = &pipe_;
    ULONG i;

    (void)dev; (void)ep;
    *out = NULL;
    if (p->open || caps->Transfers > XQ || caps->MaxLength > 0x10000UL) return RDCUCL_E_PARAM;
    memset(p, 0, sizeof(*p));
    p->slots = caps->Transfers;
    p->max = caps->MaxLength;
    p->packets_cap = caps->MaxPackets;
    p->grant = sel_grant;
    p->alt_bytes = sel_alt_bytes;
    p->service_us = cam_speed == RDCU_SPEED_HIGH ? 125UL << (camera_interval - 1) : 1000;
    p->table = RdcuSvcMemAlloc(p->slots * (80 + p->packets_cap * 16));
    if (!p->table) return RDCUCL_E_NOMEM;
    for (i = 0; i < p->slots; ++i) {
        p->bounce[i] = dma_take(p->max, boundary_of(p->max));
        if (!p->bounce[i]) {
            while (i) dma_give(p->bounce[--i], p->max);
            RdcuSvcMemFree(p->table);
            return RDCUCL_E_NOMEM;
        }
    }
    p->open = 1;
    *out = p;
    return RDCUCL_OK;
}

static void complete(unsigned i, RDCUCL_STATUS st)
{
    RDCUCL_XFER *x = queue[i].x;
    queue[i].used = 0;
    pipe_.outstanding -= x->PacketCount;
    x->Status = st;
    x->Complete(x);
}

RDCUCL_STATUS RdcuClPipeClose(RDCUCL_PIPE *p)
{
    unsigned i;
    if (close_busy) {
        --close_busy;
        return RDCUCL_E_BUSY;
    }
    for (i = 0; i < XQ; ++i)
        if (queue[i].used) complete(i, RDCUCL_E_CANCELLED);
    for (i = 0; i < p->slots; ++i) dma_give(p->bounce[i], p->max);
    RdcuSvcMemFree(p->table);
    p->open = 0;
    return RDCUCL_OK;
}

RDCUCL_STATUS RdcuClPipeReset(RDCUCL_PIPE *p) { (void)p; return RDCUCL_OK; }

RDCUCL_STATUS RdcuClXferSubmit(RDCUCL_XFER *x)
{
    struct RdcuClPipe *p = x->Pipe;
    ULONG earliest = now_us + 1000;
    unsigned i, n = 0;

    for (i = 0; i < XQ; ++i) n += queue[i].used;
    for (i = 0; i < XQ && queue[i].used; ++i) ;
    if (!p->open || n >= p->slots || i == XQ || p->outstanding + x->PacketCount > p->grant) {
        ++submit_refused;
        return RDCUCL_E_BUSY;
    }
    if (p->next_us && p->next_us < earliest) ++dry_gaps;
    if (p->next_us < earliest) p->next_us = (earliest + 999) / 1000 * 1000;
    queue[i].used = 1;
    queue[i].x = x;
    queue[i].start_us = p->next_us;
    p->next_us += x->PacketCount * p->service_us;
    p->outstanding += x->PacketCount;
    return RDCUCL_OK;
}

/* The pictures the camera sends at a packet's time. */
static void packet(RDCUCL_XFER *x, ULONG i, ULONG t_us)
{
    UCHAR *b = (UCHAR *)x->Buffer + x->Packets[i].Offset;
    ULONG size = probe[3] - 1, total = sizes[size].bytes;
    ULONG data = pipe_.alt_bytes < payload_for(size) ? pipe_.alt_bytes : payload_for(size);
    ULONG k = (t_us % FRAME_US) / pipe_.service_us, at, n, j;

    data -= 2;
    x->Packets[i].Status = RDCUCL_OK;
    x->Packets[i].Actual = 0;
    at = k * data;
    if (at >= total) return;
    n = total - at < data ? total - at : data;
    for (j = 0; j < n; ++j)             /* each byte tells its place */
        b[2 + j] = (UCHAR)((at + j) * 7 + (at + j) / 251);
    b[0] = 2;
    b[1] = (UCHAR)(((t_us / FRAME_US) & 1) | (at + n == total ? 2 : 0));
    x->Packets[i].Actual = n + 2;
}

/* A pass: every transfer whose time has gone by completes, in order. */
static void pass_completions(void)
{
    for (;;) {
        unsigned i, first = XQ;
        ULONG k;
        RDCUCL_XFER *x;

        for (i = 0; i < XQ; ++i)
            if (queue[i].used &&
                (first == XQ || queue[i].start_us < queue[first].start_us))
                first = i;
        if (first == XQ) return;
        x = queue[first].x;
        if (queue[first].start_us + x->PacketCount * pipe_.service_us > now_us) return;
        for (k = 0; k < x->PacketCount; ++k)
            packet(x, k, queue[first].start_us + k * pipe_.service_us);
        x->StartFrame = queue[first].start_us / 1000;
        complete(first, RDCUCL_OK);
    }
}

RDCUCL_TOKEN RdcuClLock(RDCUCL_HOST *host) { (void)host; return 0; }
void RdcuClUnlock(RDCUCL_HOST *host, RDCUCL_TOKEN t) { (void)host; (void)t; }
ULONG RdcuClClockMs(void) { return now_us / 1000; }
void RdcuClStall(ULONG us) { now_us += us; }
void RdcuClWakeWork(RDCUCL_HOST *host) { (void)host; }
BOOLEAN RdcuClLogLine(const char *text) { (void)text; return TRUE; }
PVOID RdcuClMemAlloc(ULONG size)
{
    void *p = rdcu_big_alloc(size);
    if (p) memset(p, 0, size);
    return p;
}
void RdcuClMemFree(PVOID p) { rdcu_big_free(p); }

/* ------------------------------------------------- the adapter's answers */

ULONG RdcuClAcPipeLimits(void) { return 0; }

void RdcuClAcStreamBytes(ULONG bytes, ULONG slots, ULONG packets, int sg,
                        ULONG *pipe_bytes, ULONG *table_bytes, ULONG *boundary)
{
    (void)sg;
    *pipe_bytes = 128;
    *table_bytes = slots * (80 + packets * 16);
    *boundary = boundary_of(bytes);
}

RDCUCL_STATUS RdcuClAcStreamInfo(RDCUCL_PIPE *p, RDCU_ISO_INFO *iso, ULONG *slots)
{
    *slots = p->slots;
    if (iso) {
        memset(iso, 0, sizeof(*iso));
        iso->IntervalUframes = p->service_us / 125;
        /* QEMU's xHCI states an isochronous scheduling threshold of 7 frames */
        iso->Lead = hc_type == RDCU_CAM_HC_XHCI ? 8 : 2;
        iso->MaxPackets = p->grant;
        iso->MaxPacketBytes = p->alt_bytes;
    }
    return RDCUCL_OK;
}

/* ------------------------------------------------------- the class binding */

static const RDCUCL_CB_ROW *row;
static struct { RDCUCL_INST *inst; int used; } bound;

RDCUCL_STATUS RdcuClCbRegister(const RDCUCL_CB_ROW *r) { row = r; return RDCUCL_OK; }
RDCUCL_STATUS RdcuClChAttach(const RDCUCL_CLASS *cls, ULONG flags, RDCU_HOST *rhost,
                             RDCU_DEV *dev, const UCHAR *iface, const UCHAR *end,
                             RDCUCL_HOST **host)
{
    RDCUCL_STATUS rc;
    (void)flags; (void)rhost; (void)dev; (void)end;
    rc = cls->Attach((RDCUCL_HOST *)&bound, &device, iface[2], &bound.inst);
    if (rc == RDCUCL_OK) {
        bound.used = 1;
        *host = (RDCUCL_HOST *)&bound;
    }
    return rc;
}
void RdcuClChDetach(const RDCUCL_CLASS *cls, RDCU_DEV *rdev)
{
    (void)rdev;
    if (bound.used) cls->Detach(bound.inst);
    bound.used = 0;
}
RDCUCL_INST *RdcuClChInst(const RDCUCL_HOST *host) { (void)host; return bound.inst; }
RDCU_DEV *RdcuClChDev(const RDCUCL_HOST *host) { (void)host; return (RDCU_DEV *)&device; }
BOOLEAN RdcuClChHold(RDCUCL_HOST *host) { (void)host; return TRUE; }
void RdcuClChRelease(RDCUCL_HOST *host) { (void)host; }
void RdcuClChService(const RDCUCL_CLASS *cls)
{
    ULONG not_before = 0;
    if (bound.used && cls->Work) (void)cls->Work(bound.inst, &not_before);
}

/* ------------------------------------------------------------- the scenes */

static const struct rdcu_vpart *vp;
static RDCU_HOST rhost;
static UCHAR reply[0x8000];
static unsigned dma_other_pages;
static void *dma_other[256];

static unsigned long replied;            /* the last call's retlen */

static unsigned short call(unsigned short fn, unsigned long arg1)
{
    struct rdcu_apireq r;
    struct rdcu_vcaller c;
    unsigned short rc;
    if (fn == RDCU_FN_CAM_START) asked = (unsigned)arg1;
    memset(&r, 0, sizeof(r));
    r.fn = fn;
    r.arg0 = 0;
    r.arg1 = arg1;
    r.buflen = sizeof(reply);
    c.vm = 1;
    rc = rdcu_vpart_call(vp, &r, reply, &c);
    replied = r.retlen;
    return rc;
}

/* A camera on a controller, the block and the heap holding so much already. */
static void plug(const char *name, ULONG hc, ULONG speed, ULONG payload,
                 ULONG other_dma_kb, ULONG other_heap_kb, ULONG heap_kb)
{
    static UCHAR *block;
    ULONG i;

    scene = name;
    hc_type = hc;
    cam_speed = speed;
    camera_payload = payload;
    if (!block) block = (UCHAR *)malloc(1024UL * 1024 + 4096);
    memset(&dma_pool, 0, sizeof(dma_pool));
    CHECK(rdcu_pool_adopt(&dma_pool, (u32)(((ULONG)block + 4095) & ~4095UL),
                          0x01000000UL, 1024UL * 1024));
    dma_other_pages = (unsigned)(other_dma_kb / 4);
    for (i = 0; i < dma_other_pages; ++i) dma_other[i] = dma_take(4096, 0);
    heap_used = other_heap_kb * 1024;
    heap_most = heap_kb * 1024;
    memset(queue, 0, sizeof(queue));
    memset(&pipe_, 0, sizeof(pipe_));
    memset(&rdcu_offered, 0, sizeof(rdcu_offered));
    rdcu_offered.settings.entries[RDCU_SET_ISO_QUEUE_MS].value = queue_setting;
    /* as the cores are started (rdcuvrun.c) */
    if (rdcu_offered.settings.entries[RDCU_SET_ISO_QUEUE_MS].value > RDCU_VXD_ISO_QUEUE_MS)
        rdcu_offered.settings.entries[RDCU_SET_ISO_QUEUE_MS].value = RDCU_VXD_ISO_QUEUE_MS;
    rdcu_offered.pci[0].bdf = 0x38;
    rdcu_offered.pci[0].type = (UCHAR)hc;
    rhost.bdf = 0x38;
    camera_build();
    heap_start = heap_used;
    CHECK(row->Attach(&rhost, (RDCU_DEV *)&device, config + 9, config + config_len) == RDCUCL_OK);
    submit_refused = dry_gaps = 0;
}

static void unplug(void)
{
    unsigned i;
    CHECK(call(RDCU_FN_CAM_STOP, 0) == RDCU_E_OK);
    CHECK(!pages_out);                  /* given back at the stop, not the detach */
    row->Leaving((RDCU_DEV *)&device);
    RdcuClChDetach(&RdcuVdClass, (RDCU_DEV *)&device);
    CHECK(!ring_count);
    CHECK(!pages_out && dma_out == dma_other_pages * 4096UL);
    CHECK(heap_used == heap_start);      /* all the camera's given back */
    for (i = 0; i < dma_other_pages; ++i) dma_give(dma_other[i], 4096);
}

/* A piece of a picture holds the bytes of its own places. */
static int in_place(const UCHAR *p, ULONG at, ULONG n)
{
    ULONG i;
    for (i = 0; i < n; ++i, ++at)
        if (p[i] != (UCHAR)(at * 7 + at / 251)) return 0;
    return 1;
}

/* Passes every gap ms for ms, the program reading what there is; the
   pictures it got whole. */
static unsigned run(ULONG ms, ULONG gap)
{
    ULONG end = now_us + ms * 1000;
    unsigned whole = 0;
    ULONG last = 0;

    while (now_us < end) {
        now_us += gap * 1000;
        pass_completions();
        rdcu_vpart_service(now_us / 1000);
        if (call(RDCU_FN_CAM_FRAME, 0) == RDCU_E_OK) {
            const struct rdcu_frame *f = (const struct rdcu_frame *)reply;
            ULONG got = replied - sizeof(*f), total = f->size;
            struct rdcu_apireq r;
            struct rdcu_vcaller c;
            int right = replied > sizeof(*f) && in_place(reply + sizeof(*f), 0, got);

            CHECK(total == sizes[asked].bytes && f->type == RDCU_CAM_YUY2);
            CHECK(f->w == sizes[asked].w && f->h == sizes[asked].h);
            CHECK(f->seq > last);       /* a new picture each time */
            last = f->seq;
            memset(&r, 0, sizeof(r));
            r.fn = RDCU_FN_CAM_FRAME;
            r.buflen = sizeof(reply);
            c.vm = 1;
            while (got < total) {
                r.arg1 = got;
                if (rdcu_vpart_call(vp, &r, reply, &c) != RDCU_E_OK || !r.retlen) break;
                right &= in_place(reply, got, r.retlen);
                got += r.retlen;
            }
            CHECK(got == total && right);
            ++whole;
        }
    }
    return whole;
}

static ULONG largest_free(void)
{
    struct rdcu_cam_run runs[VCAM_RUNS];
    unsigned n = rdcu_run_dma_runs(runs, VCAM_RUNS, cam_run_put), i;
    ULONG most = 0;
    for (i = 0; i < n; ++i)
        if (runs[i].bytes > most) most = runs[i].bytes;
    return most;
}

/* The stream running is the size asked, YUY2, at the alternate the camera's
   payload for it needs. */
static void started(unsigned size)
{
    const USHORT *alts = cam_speed == RDCU_SPEED_HIGH ? high_alts : full_alts;
    unsigned nalts = cam_speed == RDCU_SPEED_HIGH ? 7 : 5, i;

    for (i = 0; i < nalts - 1; ++i)
        if (alt_bytes(alts[i]) >= payload_for(size)) break;
    CHECK(probe[2] == 1 && probe[3] == size + 1);
    CHECK(pipe_.alt_bytes == alt_bytes(alts[i]));
}

/* Every size runs, shows pictures at the usual pace, goes on through late
   passes and through a queue run dry, and stops with nothing kept. */
static void every_size(const char *name, ULONG hc, ULONG speed, ULONG payload, unsigned nsizes,
                       ULONG ahead_ms)
{
    unsigned s, whole;
    unsigned short rc;

    for (s = 0; s < nsizes; ++s) {
        /* what else the block holds, xHCI's rings and contexts being more,
           and the heap Windows gives: 1 MB, 512 KB more for an xHCI */
        plug(name, hc, speed, payload, hc == RDCU_CAM_HC_XHCI ? 256 : 128,
             hc == RDCU_CAM_HC_XHCI ? 0 : 16, hc == RDCU_CAM_HC_XHCI ? 1536 : 1024);
        /* the listing takes every size */
        CHECK(call(RDCU_FN_CAM_MODES, 0) == RDCU_E_OK);
        CHECK(((const struct rdcu_cammode *)reply)[s].maxsize);
        rc = call(RDCU_FN_CAM_START, s);
        if (rc != RDCU_E_OK) printf("%s size %u: start answered %u\n", name, s, (unsigned)rc);
        CHECK(rc == RDCU_E_OK && pipe_.open);
        if (pipe_.open) {
            started(s);
            CHECK(largest_free() >= VCAM_DMA_KEEP);
            /* the longest time ahead that fits, and no buffer of it in the heap
               (xHCI's own pipe takes 75 KB of it) */
            CHECK(pipe_.slots * pipe_.packets_cap * pipe_.service_us / 1000 == ahead_ms);
            CHECK(heap_used - heap_start < 128UL * 1024);
            whole = run(3000, 10);
            CHECK(whole >= 12);         /* 15 sent */
            CHECK(!dry_gaps);
            (void)run(3000, 55);        /* late passes: pictures may be lost */
            (void)run(3000, 77);
            (void)run(3000, 2000);      /* the queue runs dry */
            CHECK(dry_gaps);
            whole = run(3000, 10);
            CHECK(whole >= 12);
            CHECK(!submit_refused);
            printf("%s size %u: queue %lu ms in %lu transfers\n", name, s,
                   (unsigned long)(pipe_.slots * pipe_.packets_cap * pipe_.service_us / 1000),
                   (unsigned long)pipe_.slots);
        }
        unplug();
    }
}

int main(void)
{
    unsigned n;
    scene = "part";
    CHECK(rdcu_vpart_add(rdcu_vcam_part) && row);
    {
        struct rdcu_apireq r;
        memset(&r, 0, sizeof(r));
        r.fn = RDCU_FN_CAM_DEVS;
        vp = rdcu_vpart_of(&r);
        CHECK(vp != NULL);
    }

    every_size("EHCI, 3060 bytes asked", RDCU_CAM_HC_EHCI, RDCU_SPEED_HIGH, 3060, NSIZES, 21);
    every_size("EHCI, 3072 bytes asked", RDCU_CAM_HC_EHCI, RDCU_SPEED_HIGH, 3072, NSIZES, 21);
    every_size("EHCI, asks by size", RDCU_CAM_HC_EHCI, RDCU_SPEED_HIGH, PAYLOAD_BY_SIZE, NSIZES, 120);
    every_size("xHCI, 3060 bytes asked", RDCU_CAM_HC_XHCI, RDCU_SPEED_HIGH, 3060, NSIZES, 21);
    every_size("xHCI, asks by size", RDCU_CAM_HC_XHCI, RDCU_SPEED_HIGH, PAYLOAD_BY_SIZE, NSIZES, 120);
    every_size("UHCI", RDCU_CAM_HC_UHCI, RDCU_SPEED_FULL, PAYLOAD_BY_SIZE, 2, 128);
    every_size("OHCI", RDCU_CAM_HC_OHCI, RDCU_SPEED_FULL, PAYLOAD_BY_SIZE, 2, 128);

    /* The block nearly full: a shorter queue, then a refusal, nothing lost. */
    plug("block holds 288 KB", RDCU_CAM_HC_EHCI, RDCU_SPEED_HIGH, 3060, 288, 16, 1024);
    CHECK(call(RDCU_FN_CAM_START, 1) == RDCU_E_OK);
    CHECK(pipe_.open && largest_free() >= VCAM_DMA_KEEP);
    CHECK(pipe_.slots == 7 && pipe_.packets_cap == 21);     /* 18.4 ms */
    CHECK(run(2000, 10) >= 7);
    unplug();
    plug("block holds 800 KB", RDCU_CAM_HC_EHCI, RDCU_SPEED_HIGH, 3060, 800, 16, 1024);
    CHECK(call(RDCU_FN_CAM_START, 1) == RDCU_E_SMALL);
    unplug();
    /* A size whose listing only a short queue takes. */
    plug("listed at a short queue", RDCU_CAM_HC_EHCI, RDCU_SPEED_HIGH, PAYLOAD_BY_SIZE, 600, 16, 1024);
    CHECK(call(RDCU_FN_CAM_MODES, 0) == RDCU_E_OK);
    CHECK(((const struct rdcu_cammode *)reply)[2].maxsize);
    unplug();

    /* A try whose pipe cannot be closed, at a reset's gate: the stop's refusal
       is the answer, no other time or rate is tried, and once the gate is open
       the stop is done and the camera starts again. */
    for (camera_rates = 1; camera_rates <= 2; ++camera_rates) {
        plug("a close refused", RDCU_CAM_HC_EHCI, RDCU_SPEED_HIGH, 3060, 128, 16, 1024);
        close_busy = 2;
        probes = 0;
        CHECK(call(RDCU_FN_CAM_START, 1) == RDCU_E_BUSY);
        CHECK(!close_busy && pipe_.open);
        n = probes;
        CHECK(call(RDCU_FN_CAM_STOP, 0) == RDCU_E_OK);
        CHECK(!pipe_.open && probes == n);
        CHECK(call(RDCU_FN_CAM_START, 1) == RDCU_E_OK && pipe_.open);
        CHECK(run(2000, 10) >= 4);
        unplug();
    }
    camera_rates = 1;

    /* A stop refused for memory is the answer too: no second rate is asked. */
    for (camera_rates = 1; camera_rates <= 2; ++camera_rates) {
        plug("a stop refused", RDCU_CAM_HC_EHCI, RDCU_SPEED_HIGH, 3060, 128, 16, 1024);
        select0_fail = 2;
        probes = 0;
        CHECK(call(RDCU_FN_CAM_START, 1) == RDCU_E_SMALL);
        CHECK(!select0_fail);
        if (camera_rates == 1) n = probes;
        else CHECK(probes == n);
        unplug();
    }
    camera_rates = 1;

    /* An xHCI with its 8 ms lead: seven transfers' room is not enough. */
    plug("xHCI holds 384 KB", RDCU_CAM_HC_XHCI, RDCU_SPEED_HIGH, 3060, 384, 0, 1536);
    CHECK(call(RDCU_FN_CAM_START, 1) == RDCU_E_SMALL);
    unplug();

    /* A ring of 128 packets: the longest queue that it holds whole. */
    camera_interval = 3;
    usual_ring = 1;
    plug("the usual ring", RDCU_CAM_HC_EHCI, RDCU_SPEED_HIGH, 3060, 128, 16, 1024);
    CHECK(call(RDCU_FN_CAM_MODES, 0) == RDCU_E_OK);
    CHECK(((const struct rdcu_cammode *)reply)[1].maxsize);
    CHECK(call(RDCU_FN_CAM_START, 1) == RDCU_E_OK && pipe_.open);
    CHECK(pipe_.slots * pipe_.packets_cap <= 128 && !submit_refused);
    CHECK(run(2000, 10) >= 4);
    unplug();
    usual_ring = 0;
    camera_interval = 1;

    /* No deep ring to be had, the block being nearly full: a size is listed
       where it starts, and one that cannot is short of memory. */
    for (n = 0; n < 4; ++n) {
        static const struct { ULONG payload, held; unsigned starts; } full[4] = {
            { PAYLOAD_BY_SIZE, 672, 2 }, { PAYLOAD_BY_SIZE, 696, 0 },
            { 3060, 300, NSIZES }, { 3060, 696, 0 }
        };
        unsigned size, ran = 0;
        for (size = 0; size < NSIZES; ++size) {
            unsigned short rc;
            int listed;
            plug("block nearly full", RDCU_CAM_HC_EHCI, RDCU_SPEED_HIGH,
                 full[n].payload, full[n].held, 16, 1024);
            CHECK(call(RDCU_FN_CAM_MODES, 0) == RDCU_E_OK);
            listed = ((const struct rdcu_cammode *)reply)[size].maxsize != 0;
            rc = call(RDCU_FN_CAM_START, size);
            CHECK(rc == RDCU_E_OK || rc == RDCU_E_SMALL);
            CHECK(listed == (rc == RDCU_E_OK));
            if (rc == RDCU_E_OK) { started(size); ++ran; }
            unplug();
        }
        CHECK(ran == full[n].starts);
    }

    /* The free pages in three runs of 34, 28 and 28: the ring comes out of the
       first and leaves no run of 128 KB, and the listing knows it. */
    for (n = 0; n < NSIZES; ++n) {
        unsigned k, i, given = 0;
        unsigned short rc;
        int listed;
        plug("free pages in pieces", RDCU_CAM_HC_EHCI, RDCU_SPEED_HIGH,
             PAYLOAD_BY_SIZE, 0, 16, 1024);
        for (k = 0; k < 256 && (dma_other[k] = dma_take(4096, 0)) != NULL; ++k)
            ;
        CHECK(k >= 34 + 1 + 28 + 1 + 28);
        /* given back but for the two pages between; the unplug returns the rest */
        for (i = 0; i < k; ++i)
            if (i < 34 + 1 + 28 + 1 + 28 && i != 34 && i != 34 + 1 + 28)
                dma_give(dma_other[i], 4096);
            else
                dma_other[given++] = dma_other[i];
        dma_other_pages = given;
        CHECK(call(RDCU_FN_CAM_MODES, 0) == RDCU_E_OK);
        listed = ((const struct rdcu_cammode *)reply)[n].maxsize != 0;
        rc = call(RDCU_FN_CAM_START, n);
        CHECK(!listed && rc == RDCU_E_SMALL);
        unplug();
    }

    /* A second run of 32 pages past the ring's: the 128 KB stay. */
    for (n = 0; n < NSIZES; ++n) {
        unsigned k, i, given = 0;
        plug("a run of 128 KB past the ring", RDCU_CAM_HC_EHCI, RDCU_SPEED_HIGH,
             PAYLOAD_BY_SIZE, 0, 16, 1024);
        for (k = 0; k < 256 && (dma_other[k] = dma_take(4096, 0)) != NULL; ++k)
            ;
        CHECK(k >= 200 + 1 + 32);
        for (i = 0; i < k; ++i)
            if (i < 200 + 1 + 32 && i != 200) dma_give(dma_other[i], 4096);
            else dma_other[given++] = dma_other[i];
        dma_other_pages = given;
        CHECK(call(RDCU_FN_CAM_MODES, 0) == RDCU_E_OK);
        CHECK(((const struct rdcu_cammode *)reply)[n].maxsize);
        CHECK(call(RDCU_FN_CAM_START, n) == RDCU_E_OK && pipe_.open);
        unplug();
    }

    /* No time ahead asked (RdcUsbIsoQueueMs=0): EHCI's usual ring of 128
       packets, which 512-byte packets every 125 us overfill, so that no size
       is listed that the start refuses. */
    queue_setting = 0;
    for (n = 0; n < NSIZES; ++n) {
        unsigned short rc;
        int listed;
        plug("no queue asked", RDCU_CAM_HC_EHCI, RDCU_SPEED_HIGH, 512, 0, 16, 1024);
        CHECK(call(RDCU_FN_CAM_MODES, 0) == RDCU_E_OK);
        listed = ((const struct rdcu_cammode *)reply)[n].maxsize != 0;
        rc = call(RDCU_FN_CAM_START, n);
        CHECK(!listed && rc == RDCU_E_UNSUPPORTED);
        unplug();
    }
    queue_setting = 320;

    if (failures) {
        printf("%d checks failed\n", failures);
        return 1;
    }
    printf("Win386 camera stream model passed\n");
    return 0;
}
