
/* Camera dispatch on a fake video core (record 0036, step C2). */
#ifndef RDCU_POOL_MAX_KB
#error the build gives the pool's most in KB (rdcuinit.inc, RDCU_POOL_MAX)
#endif
#include <stdio.h>
#include <string.h>
#include "rdcucamp.h"
#undef RDCU_E_IO
#undef RDCU_E_BUSY
#include "rdcucamg.h"
#include "rdcucmsg.h"
#include "rdcuapic.h"

struct RdcuClInst {
    const char *name;
    int streaming, held, ready, starts;
    RDCUCL_STATUS stop_status, read_status;
    RDCUVD_HOSTCFG cfg;
};

static RDCUVD_PLAN estimate, actual;
static struct rdcu_cam_run heap[4], pages[4];
static struct rdcu_cam_block pipe_blocks[2];
static ULONG heap_bytes, page_bytes, entries, lead, submit, reserved;
static unsigned heap_runs, page_runs;
static char logged[160];
static RDCU_ISO_INFO pipe_info;
static int use_pipe_info;
static unsigned checks, failures;
static ULONG now, read_delay, seen_size, far_buf;
static unsigned stop_calls, start_count;

static ULONG clock_ms(void)
{
    return now;
}

#define CHECK(cond) do { \
    ++checks; \
    if (!(cond)) { ++failures; printf("FAIL %u\n", (unsigned)__LINE__); } \
} while (0)

static ULONG advertised = 153600;
/* The rates the fixture's frame lists, and what its last start asked. */
static ULONG rates[3] = { 333333 };
static unsigned nrates = 1;
static ULONG last_interval;
/* A camera whose alternate follows the rate: 1,024 bytes a microframe at 30
   frames a second, 512 below 16. */
static int by_rate;
static ULONG shipped_pages;

static void info(RDCUCL_INST *inst, WINUSB_CAMERA *out)
{
    memset(out, 0, sizeof(*out));
    strcpy(out->Name, inst->name);
    out->Streaming = (UCHAR)inst->streaming;
    out->NumFormats = 2;
    out->Format[0].FourCC = WINUSB_FCC_YUY2;
    out->Format[0].NumFrames = 1;
    out->Format[0].Frame[0].Width = 320;
    out->Format[0].Frame[0].Height = 240;
    out->Format[0].Frame[0].MaxFrameSize = advertised;
    out->Format[0].Frame[0].NumIntervals = nrates;
    memcpy(out->Format[0].Frame[0].Interval, rates, nrates * sizeof(rates[0]));
    out->Format[1].FourCC = WINUSB_FCC_MJPG;
    out->Format[1].NumFrames = 1;
    out->Format[1].Frame[0] = out->Format[0].Frame[0];
}

static RDCUCL_STATUS set_host(RDCUCL_INST *inst, const RDCUVD_HOSTCFG *cfg)
{
    inst->cfg = *cfg;
    CHECK(cfg->QueueMs == RDCU_CAM_QUEUE_MS && RDCU_CAM_QUEUE_MS == 120 && cfg->Pieces == 1);
    /* The preview's transfer limit, passed to the core (rdcuvdco.h XferMax). */
    CHECK(cfg->XferMax == RDCU_CAM_XFER_MAX && RDCU_CAM_XFER_MAX == 29);
    CHECK(cfg->Plan != NULL && cfg->Context != NULL);
    return RDCUCL_OK;
}

static int no_room;
static RDCUCL_STATUS core_refusal;
static RDCUCL_STATUS preview_status = RDCUCL_OK;
static ULONG first_bytes;

static RDCUCL_STATUS start(RDCUCL_INST *inst, const WINUSB_VID_START *in,
                            WINUSB_VID_STATUS *out)
{
    RDCUCL_STATUS rc;
    (void)out;
    CHECK(in->Format < 2 && in->Frame == 0 &&
          (in->Interval == rates[0] || (nrates > 1 && in->Interval == rates[1]) ||
           (nrates > 2 && in->Interval == rates[2])));
    last_interval = in->Interval;
    if (by_rate) {
        actual.Interval = in->Interval;
        actual.PacketBytes = in->Interval < 600000UL ? 1024 : 512;
        actual.TransferBytes = actual.Packets * actual.PacketBytes;
    }
    ++inst->starts;
    ++start_count;
    /* The core's own buffers, taken before the plan is asked again. */
    if (by_rate == 1 && actual.Transfers * ((actual.TransferBytes + 4095) / 4096) > shipped_pages)
        return RDCUCL_E_NOMEM;
    if (no_room) return RDCUCL_E_NOMEM;     /* the core's own allocations */
    if (core_refusal) return core_refusal;  /* the core's, before the plan is asked */
    rc = inst->cfg.Plan(inst->cfg.Context, &actual);
    if (rc == RDCUCL_OK) inst->streaming = 1;
    return rc;
}

static RDCUCL_STATUS stop(RDCUCL_INST *inst)
{
    ++stop_calls;
    if (inst->stop_status) return inst->stop_status;
    inst->streaming = inst->held = 0;
    return RDCUCL_OK;
}

static LONG read_frame(RDCUCL_INST *inst, ULONG offset, UCHAR *out, ULONG size,
                       WINUSB_VID_FRAME_HDR *hdr)
{
    static const UCHAR pixels[] = { 1, 2, 3, 4, 5, 6 };
    now += read_delay;
    seen_size = size;
    if (inst->read_status) return inst->read_status;
    if (!offset) {
        inst->held = 0;
        if (!inst->ready) return RDCUCL_E_BUSY;
        inst->ready = 0;
        inst->held = 1;
        hdr->Sequence = 8;
        hdr->Bytes = sizeof(pixels);
        hdr->Width = 320;
        hdr->Height = 240;
        hdr->FourCC = WINUSB_FCC_YUY2;
    }
    if (!inst->held) return RDCUCL_E_BUSY;
    if (offset > sizeof(pixels)) offset = sizeof(pixels);
    if (size > sizeof(pixels) - offset) size = sizeof(pixels) - offset;
    memcpy(out, pixels + offset, size);
    if (offset + size == sizeof(pixels)) inst->held = 0;
    return (LONG)size;
}

static RDCUCL_STATUS preview(RDCUCL_INST *inst, const WINUSB_VID_START *in,
                              RDCUVD_PLAN *plan)
{
    (void)inst;
    *plan = estimate;
    if (by_rate) {
        plan->Interval = in->Interval;
        plan->PacketBytes = in->Interval < 600000UL ? 1024 : 512;
        plan->TransferBytes = plan->Packets * plan->PacketBytes;
    }
    if (in->Format == 1) plan->Iso = 0;
    return preview_status;
}

static RDCUCL_STATUS stream_info(RDCUCL_PIPE *pipe, RDCU_ISO_INFO *iso, ULONG *slots)
{
    CHECK(pipe == actual.Pipe && iso != NULL);
    *iso = pipe_info;
    *slots = actual.Transfers;
    return RDCUCL_OK;
}

/* The largest pool, RDCU_POOL_MAX 6592 KB, splits into 2,636 KB of heap
   and 989 DMA pages (docs/testing/build-checks.md), and the default, 3840
   KB, into 1,536 KB and 576; both here empty, before
   any controller's or other device's allocation, the pages from a 64 KB
   boundary. The adapter's sizes are the DOS image's (wcc386 -zp4): a pipe
   of 112 bytes, a slot of 168 and a packet of 16 (rdcuclad.c
   RdcuClAcStreamBytes, AdBoundary); 64 page-block entries (rdcuos.c
   RDCU_BIG_MAX). */
#define SHIPPED_HEAP (2636UL * 1024)
#define DEFAULT_HEAP (1536UL * 1024)
#define DEFAULT_PAGES 576
#define SHIPPED_PAGES 989
static ULONG shipped_heap_bytes = SHIPPED_HEAP;
#define SHIPPED_PAGE_BASE 0x400000UL
static int shipped;
static ULONG shipped_pages;
static unsigned shipped_hc;
static struct rdcu_cam_run shipped_heap[4], shipped_runs[4];
static struct rdcu_cam_block shipped_blocks[RDCU_CAM_XFER_MAX + RDCU_CAM_BLOCKS];

static void shipped_stream_bytes(ULONG bytes, ULONG transfers, ULONG packets, int sg,
                                 ULONG *pipe, ULONG *table, ULONG *boundary)
{
    ULONG b = 4096;
    ULONG pages = sg && !packets ? (bytes + 4095) / 4096 : 0;
    *pipe = 112;
    *table = transfers * (168 + pages * 4 + packets * 16);
    while (b < bytes) b <<= 1;
    *boundary = b;
}

static unsigned shipped_pool_runs(int is_pages, void *runs, unsigned capacity,
                                  void (*put)(void *, unsigned, ULONG, ULONG))
{
    CHECK(capacity == 4);
    if (is_pages) put(runs, 0, SHIPPED_PAGE_BASE, shipped_pages * 4096);
    else put(runs, 0, 0x100000UL, shipped_heap_bytes);
    return 1;
}

static unsigned shipped_pool_entries(void)
{
    return 64;
}

static RDCUCL_STATUS shipped_budget(const RDCUVD_PLAN *plan, int negotiated,
                                    struct rdcu_cam_budget *out)
{
    static const struct rdcu_cam_plan_ops ops = {
        stream_info, shipped_stream_bytes, shipped_pool_runs, shipped_pool_entries
    };
    static const struct rdcu_cam_plan_scratch scratch = {
        shipped_heap, shipped_runs, 4, 4, shipped_blocks
    };
    return rdcu_cam_plan_budget(&ops, &scratch, plan, negotiated, shipped_hc, 320, out);
}

static RDCUCL_STATUS budget(RDCUCL_INST *inst, const RDCUVD_PLAN *plan,
                             int negotiated, struct rdcu_cam_budget *out)
{
    static const struct rdcu_cam_plan_ops plan_ops = { stream_info, NULL, NULL, NULL };
    static const struct rdcu_cam_plan_scratch scratch = { 0 };
    unsigned i;
    (void)inst;
    CHECK(plan == &actual || !negotiated);
    if (shipped) return shipped_budget(plan, negotiated, out);
    if (negotiated && use_pipe_info)
        return rdcu_cam_plan_budget(&plan_ops, &scratch, plan, 1, RDCU_CAM_HC_EHCI, 320, out);
    memset(heap, 0, sizeof(heap));
    memset(pages, 0, sizeof(pages));
    if (heap_runs) heap[0].bytes = heap_bytes;
    for (i = 0; i < page_runs; ++i) {
        pages[i].base = 4096 + i * (page_bytes + 4096);
        pages[i].bytes = page_bytes;
    }
    if (first_bytes) {          /* the first run, with the others past it */
        pages[0].bytes = first_bytes;
        for (i = 1; i < page_runs; ++i) pages[i].base += 0x100000UL;
    }
    out->heap = heap;
    out->heap_count = heap_runs;
    out->pages = pages;
    out->page_count = page_runs;
    out->page_capacity = 4;
    out->entries = entries;
    out->queued_us = plan->QueuedUs;
    out->max_packets = 4096;
    out->lead_us = lead;
    out->submit_us = submit;
    out->reserved_transfers = negotiated ? reserved : 0;
    out->extra = pipe_blocks;
    out->extra_count = 2;
    return RDCUCL_OK;
}

static void log_line(int reason, ULONG value, ULONG granted_ms)
{
    if (reason == RDCU_CAM_NOTICE_GRANT) sprintf(logged, RDCU_CAM_LOG_TIME, value, granted_ms);
    else if (reason == RDCU_CAM_NOTICE_TIME) strcpy(logged, RDCU_CAM_LOG_TIMING);
    else if (reason == RDCU_CAM_NOTICE_IDLE) strcpy(logged, RDCU_CAM_LOG_IDLE);
    else if (!value) strcpy(logged, RDCU_CAM_LOG_POOL_MOST);
    else {
        CHECK(value == RDCU_POOL_MAX_KB);
        sprintf(logged, RDCU_CAM_LOG_POOL, value);
    }
}

/* The class binding's service, which camsvcmod.c holds the pass to. */
const RDCUCL_CLASS RdcuVdClass = { RDCUCL_CONTRACT_VERSION, "video" };
void RdcuClChService(const RDCUCL_CLASS *cls) { (void)cls; }

static const struct rdcu_cam_ops ops = {
    info, set_host, start, stop, read_frame, preview, budget, log_line
};
static struct rdcu_cam_glue glue;
static unsigned char buf[160];
static struct rdcu_apireq req;

static unsigned short call(unsigned short fn, ULONG id, ULONG arg, ULONG size)
{
    memset(&req, 0, sizeof(req));
    req.fn = fn;
    req.arg0 = id;
    req.arg1 = arg;
    req.buflen = size;
    req.buf = far_buf;
    far_buf = 0;
    memset(buf, 0xA5, sizeof(buf));
    return rdcu_api_call(&req, buf);
}

/* A frame read, so that a continuation has a frame held. */
static void prime(struct RdcuClInst *c)
{
    c->ready = 1;
    (void)call(RDCU_FN_CAM_FRAME, 1, 0, 18);
}

static void deep_queues(void)
{
    unsigned controller, mode, i;
    static const ULONG leads[] = {4, 2};  /* EHCI and xHCI fixture leads, in frames */
    static const ULONG frames[] = {614400, 38400};
    static const ULONG payloads[] = {2048, 512};
    /* The core's counts at the 65,536-byte adapter limit (rdcucamp.c's
       mirror of IsoTransfers): 65,536 / 2,048 = 32 packets of 125 us, 4 ms
       a transfer, 29 the limit (116 ms); 512 bytes leave 64 at most, 32
       asked and doubled, 8 ms a transfer, 15 for 120 ms. */
    static const ULONG max_packets[] = {32, 64};
    static const ULONG packets[] = {32, 64};
    static const ULONG transfers[] = {29, 15};
    char expected[160];

    use_pipe_info = 1;
    heap_bytes = 8 * 1024 * 1024UL;
    page_bytes = 128 * 1024UL;
    for (controller = 0; controller < 2; ++controller) {
        ULONG threshold_ms = 94 + leads[controller];
        pipe_info.IntervalUframes = 1;
        pipe_info.Lead = leads[controller];
        for (mode = 0; mode < 2; ++mode) {
            ULONG threshold_packets = threshold_ms * 8;
            estimate.FrameBytes = frames[mode];
            estimate.FrameAlloc = frames[mode] + 4096;
            estimate.PacketBytes = payloads[mode];
            estimate.Packets = 32;
            estimate.Transfers = rdcu_cam_iso_transfers(RDCU_CAM_QUEUE_MS, RDCU_CAM_XFER_MAX, 125,
                                                        max_packets[mode], &estimate.Packets);
            CHECK(estimate.Transfers == transfers[mode] && estimate.Packets == packets[mode]);
            estimate.TransferBytes = estimate.Packets * estimate.PacketBytes;
            estimate.QueuedUs = estimate.Transfers * estimate.Packets * 125;
            estimate.Iso = 1;
            actual = estimate;
            actual.QueuedUs = 42000;   /* The opened pipe supplies the timing. */
            pipe_info.MaxPacketBytes = payloads[mode];
            for (i = 0; i < 3; ++i) {
                pipe_info.MaxPackets = threshold_packets - 1 + i;
                logged[0] = 0;
                CHECK(call(RDCU_FN_CAM_START, 1, 0, 0) == (i == 2 ? RDCU_E_OK : RDCU_E_UNSUPPORTED));
                if (i == 2) CHECK(!logged[0]);
                else {
                    sprintf(expected, "dos: camera mode needs %lu ms of queue, the controller granted %lu ms; see /RTC\n",
                            threshold_ms, pipe_info.MaxPackets / 8);
                    CHECK(!strcmp(logged, expected));
                }
            }
            CHECK(call(RDCU_FN_CAM_STOP, 1, 0, 0) == RDCU_E_OK);
            /* A deep grant cannot make up for a short buffer queue. */
            pipe_info.MaxPackets = 2000;
            actual.Transfers /= 2;
            CHECK(call(RDCU_FN_CAM_START, 1, 0, 0) == RDCU_E_UNSUPPORTED);
            CHECK(!strcmp(logged, RDCU_CAM_LOG_TIMING));
        }
    }

    actual = estimate;
    pipe_info.IntervalUframes = 256;
    pipe_info.MaxPackets = 4;
    CHECK(call(RDCU_FN_CAM_START, 1, 0, 0) == RDCU_E_UNSUPPORTED);
    CHECK(!strcmp(logged, RDCU_CAM_LOG_TIMING));

    /* The preview uses the 29-transfer cap even before a pipe is opened. */
    estimate.Transfers = 29;
    estimate.QueuedUs = 105000;
    CHECK(call(RDCU_FN_CAM_MODES, 1, 0, sizeof(buf)) == RDCU_E_OK &&
          ((const struct rdcu_cammode *)buf)[0].maxsize);
    estimate.Transfers = 30;
    CHECK(call(RDCU_FN_CAM_MODES, 1, 0, sizeof(buf)) == RDCU_E_OK &&
          !((const struct rdcu_cammode *)buf)[0].maxsize);

    /* UHCI and OHCI at full speed: 16 packets of 1 ms and 8 transfers
       (128 ms). The pinned cores grant 512 packets (UHCI, UISO_TDS) and,
       at this host's 320 ms queue, 328 (OHCI: 320 x 8 / 8 + 8), both past
       the 128 buffered, so the queue passes and the bus's rate decides. */
    for (controller = 0; controller < 2; ++controller) {
        static const ULONG fs_leads[] = {4, 2};
        static const ULONG fs_grants[] = {512, 328};
        estimate.Packets = 16;
        estimate.Transfers = rdcu_cam_iso_transfers(RDCU_CAM_QUEUE_MS, RDCU_CAM_XFER_MAX, 1000,
                                                    64, &estimate.Packets);
        CHECK(estimate.Transfers == 8 && estimate.Packets == 16);
        estimate.FourCC = WINUSB_FCC_YUY2;
        estimate.Speed = RDCU_SPEED_FULL;
        estimate.EpInterval = 1;
        estimate.PacketBytes = 1023;
        estimate.TransferBytes = 16 * 1023UL;
        estimate.QueuedUs = 128000;
        /* YUY2 160 x 120 at 30 a second: 38,400 x 30 = 1,152,000 bytes a
           second against 1,023,000. Refused in the listing, and at start
           once the camera has chosen, with the timing line. */
        estimate.Width = 160;
        estimate.Height = 120;
        estimate.Interval = 333333;
        actual = estimate;
        pipe_info.IntervalUframes = 8;
        pipe_info.MaxPackets = fs_grants[controller];
        pipe_info.MaxPacketBytes = 1023;
        pipe_info.Lead = fs_leads[controller];
        CHECK(call(RDCU_FN_CAM_MODES, 1, 0, sizeof(buf)) == RDCU_E_OK &&
              !((const struct rdcu_cammode *)buf)[0].maxsize);
        logged[0] = 0;
        i = start_count;
        CHECK(call(RDCU_FN_CAM_START, 1, 0, 0) == RDCU_E_UNSUPPORTED && start_count == i + 1);
        CHECK(!strcmp(logged, RDCU_CAM_LOG_TIMING));
        /* At 15 a second, 576,000: offered and started. */
        estimate.Interval = actual.Interval = 666666;
        logged[0] = 0;
        CHECK(call(RDCU_FN_CAM_MODES, 1, 0, sizeof(buf)) == RDCU_E_OK &&
              ((const struct rdcu_cammode *)buf)[0].maxsize);
        CHECK(call(RDCU_FN_CAM_START, 1, 0, 0) == RDCU_E_OK && !logged[0]);
        CHECK(call(RDCU_FN_CAM_STOP, 1, 0, 0) == RDCU_E_OK);
        /* The rate's edge: 38,400 bytes x 10,000 (1 ms in 100 ns) against
           960 bytes x 400,000 is equal and admitted, 962 with the smallest
           payload header; one unit shorter is not. */
        estimate.PacketBytes = actual.PacketBytes = 962;
        estimate.Interval = actual.Interval = 400000;
        CHECK(call(RDCU_FN_CAM_START, 1, 0, 0) == RDCU_E_OK);
        CHECK(call(RDCU_FN_CAM_STOP, 1, 0, 0) == RDCU_E_OK);
        estimate.Interval = actual.Interval = 399999;
        CHECK(call(RDCU_FN_CAM_START, 1, 0, 0) == RDCU_E_UNSUPPORTED);
        CHECK(!strcmp(logged, RDCU_CAM_LOG_TIMING));
        /* The estimate does not hold a start back: the camera may choose a
           longer frame interval in the probe. Nor does it let one through:
           the camera may choose a shorter one. */
        actual.Interval = 400000;
        CHECK(call(RDCU_FN_CAM_MODES, 1, 0, sizeof(buf)) == RDCU_E_OK &&
              !((const struct rdcu_cammode *)buf)[0].maxsize);
        CHECK(call(RDCU_FN_CAM_START, 1, 0, 0) == RDCU_E_OK);
        CHECK(call(RDCU_FN_CAM_STOP, 1, 0, 0) == RDCU_E_OK);
        estimate.Interval = 400000;
        actual.Interval = 399999;
        CHECK(call(RDCU_FN_CAM_START, 1, 0, 0) == RDCU_E_UNSUPPORTED);
        /* NV12 is 12 bits a pixel: 28,800 bytes, 720 x 400,000 equal. */
        estimate.FourCC = actual.FourCC = WINUSB_FCC_NV12;
        estimate.PacketBytes = actual.PacketBytes = 722;
        estimate.Interval = actual.Interval = 400000;
        CHECK(call(RDCU_FN_CAM_START, 1, 0, 0) == RDCU_E_OK);
        CHECK(call(RDCU_FN_CAM_STOP, 1, 0, 0) == RDCU_E_OK);
        estimate.PacketBytes = actual.PacketBytes = 721;
        CHECK(call(RDCU_FN_CAM_START, 1, 0, 0) == RDCU_E_UNSUPPORTED);
        /* A service interval of two frames halves what the pipe carries. */
        estimate.PacketBytes = actual.PacketBytes = 722;
        estimate.EpInterval = actual.EpInterval = 2;
        CHECK(call(RDCU_FN_CAM_START, 1, 0, 0) == RDCU_E_UNSUPPORTED);
        estimate.Interval = actual.Interval = 800000;
        CHECK(call(RDCU_FN_CAM_START, 1, 0, 0) == RDCU_E_OK);
        CHECK(call(RDCU_FN_CAM_STOP, 1, 0, 0) == RDCU_E_OK);
        estimate.Interval = actual.Interval = 799999;
        CHECK(call(RDCU_FN_CAM_START, 1, 0, 0) == RDCU_E_UNSUPPORTED);
        /* Motion-JPEG's frame size is a bound, not a rate: started at
           30 a second while the camera's payload fits a packet. */
        estimate.FourCC = actual.FourCC = WINUSB_FCC_MJPG;
        estimate.PacketBytes = actual.PacketBytes = 1023;
        estimate.EpInterval = actual.EpInterval = 1;
        estimate.Width = actual.Width = 320;
        estimate.Height = actual.Height = 240;
        estimate.Interval = actual.Interval = 333333;
        actual.Payload = 1023;
        CHECK(call(RDCU_FN_CAM_START, 1, 0, 0) == RDCU_E_OK);
        CHECK(call(RDCU_FN_CAM_STOP, 1, 0, 0) == RDCU_E_OK);
        /* A payload no alternate carries is refused after the probe. */
        actual.Payload = 1024;
        logged[0] = 0;
        CHECK(call(RDCU_FN_CAM_START, 1, 0, 0) == RDCU_E_UNSUPPORTED);
        CHECK(!strcmp(logged, RDCU_CAM_LOG_TIMING));
        actual.Payload = 0;
        /* A grant below the 128 buffered packets still names both figures. */
        estimate.FourCC = actual.FourCC = WINUSB_FCC_YUY2;
        estimate.Width = estimate.Height = actual.Width = actual.Height = 0;
        pipe_info.MaxPackets = 96;
        CHECK(call(RDCU_FN_CAM_START, 1, 0, 0) == RDCU_E_UNSUPPORTED);
        sprintf(expected, "dos: camera mode needs %lu ms of queue, the controller granted 96 ms; see /RTC\n",
                94 + fs_leads[controller]);
        CHECK(!strcmp(logged, expected));
    }

    /* High speed, YUY2 1920 x 1080: 4,147,200 bytes x 1,250 (125 us in
       100 ns) is past 32 bits, against 3,072 bytes x 333,333 at 30 a
       second, refused; at 5 a second, 3,072 x 2,000,000, started. */
    estimate.FourCC = WINUSB_FCC_YUY2;
    estimate.Speed = RDCU_SPEED_HIGH;
    estimate.EpInterval = 1;
    estimate.Width = 1920;
    estimate.Height = 1080;
    estimate.Interval = 333333;
    estimate.PacketBytes = 3072;
    /* 32 packets, as with no largest transfer: the rate is read, not the timing. */
    estimate.Packets = 32;
    estimate.Transfers = 29;
    estimate.TransferBytes = 98304;
    estimate.QueuedUs = 116000;
    actual = estimate;
    pipe_info.IntervalUframes = 1;
    pipe_info.MaxPackets = 2000;
    pipe_info.MaxPacketBytes = 3072;
    pipe_info.Lead = 4;
    logged[0] = 0;
    CHECK(call(RDCU_FN_CAM_START, 1, 0, 0) == RDCU_E_UNSUPPORTED);
    CHECK(!strcmp(logged, RDCU_CAM_LOG_TIMING));
    estimate.Interval = actual.Interval = 2000000;
    CHECK(call(RDCU_FN_CAM_START, 1, 0, 0) == RDCU_E_OK);
    CHECK(call(RDCU_FN_CAM_STOP, 1, 0, 0) == RDCU_E_OK);
}

/* usb-uvc's five modes at high speed on the default and the largest pool, planned by the
   preview itself (rdcu_cam_plan_preview) on usb-uvc's alternates: 128,
   512, 1,024, 2 x 1,024 and 3 x 1,024 bytes a microframe. Its frame
   descriptors give w x h x 2 bytes for both formats. */
static UCHAR uvc_cfg[22 + 5 * 16];

static RDCUCL_STATUS uvc_plan(unsigned mode, RDCUVD_PLAN *p)
{
    static const USHORT widths[] = {160, 320, 640, 320, 640};
    static const USHORT heights[] = {120, 240, 480, 240, 480};
    static const USHORT packets[] = {128, 512, 1024, 0x0800 | 1024, 0x1000 | 1024};
    RDCU_DEV_INFO di;
    WINUSB_VID_START in;
    WINUSB_VID_FORMAT format;
    WINUSB_VID_FRAME frame;
    unsigned k, len = 22;
    /* Alternate 0 and the input header, which names the endpoint. */
    memset(uvc_cfg, 0, 22);
    uvc_cfg[0] = 9; uvc_cfg[1] = 4; uvc_cfg[2] = 1; uvc_cfg[5] = 0x0E; uvc_cfg[6] = 2;
    uvc_cfg[9] = 13; uvc_cfg[10] = 0x24; uvc_cfg[11] = 1; uvc_cfg[15] = 0x81;
    for (k = 0; k < 5; ++k) {
        UCHAR *d = uvc_cfg + len;
        memset(d, 0, 16);
        d[0] = 9; d[1] = 4; d[2] = 1; d[3] = (UCHAR)(k + 1); d[5] = 0x0E; d[6] = 2;
        d[9] = 7; d[10] = 5; d[11] = 0x81; d[12] = 5;
        d[13] = (UCHAR)packets[k]; d[14] = (UCHAR)(packets[k] >> 8); d[15] = 1;
        len += 16;
    }
    memset(&di, 0, sizeof(di));
    memset(&in, 0, sizeof(in));
    memset(&format, 0, sizeof(format));
    memset(&frame, 0, sizeof(frame));
    memset(p, 0, sizeof(*p));
    di.Speed = RDCU_SPEED_HIGH;
    di.Config = uvc_cfg;
    di.ConfigLength = len;
    in.Interval = 333333;
    format.FourCC = mode < 3 ? WINUSB_FCC_YUY2 : WINUSB_FCC_MJPG;
    frame.Width = widths[mode];
    frame.Height = heights[mode];
    frame.MaxFrameSize = (ULONG)widths[mode] * heights[mode] * 2;
    return rdcu_cam_plan_preview(&di, 1, &in, &format, &frame, RDCUCL_AC_MAX_TRANSFER,
                                 RDCU_CAM_HC_EHCI, 320, p);
}

/* EHCI's plan for either controller: xHCI's here are for its raised grant,
   which bounds no plan (camprmod.c, granted_packets, has the pinned one). */
static int uvc_offered(void)
{
    return call(RDCU_FN_CAM_MODES, 1, 0, sizeof(buf)) == RDCU_E_OK &&
           ((const struct rdcu_cammode *)buf)[0].maxsize != 0;
}

/* The frames take the heap first, as the core allocates them first; then the
   controller core's own blocks (rdcucamp.c), the pipe and its slot table, the
   bounce buffers in pages, the video core's descriptors, and the transfer
   buffers, one of 64 KB from what the heap leaves or pages. YUY2 640 x 480
   plans 29 x 21 packets of 3,072 bytes, 76 ms, short of the timing's 98:
   refused in every pool. Motion-JPEG 640 x 480 plans 29 x 32 of 2,048 bytes,
   116 ms, and fits the largest pool, not the default. */
/* Enhanced mode's queues and EHCI's usual ring of 128 descriptors, which the
   core's pool may have to grow four pages for, beside the 128 KB kept. */
static void usual_ring(void)
{
    static const unsigned short times[] = { 16, 0 };
    static const struct rdcu_cam_queues queues = { 1000, times, NULL, 32 };
    const struct rdcu_cam_queues *was = glue.queues;
    struct rdcu_cam_block ring = pipe_blocks[0], other = pipe_blocks[1];
    ULONG runs = page_runs, size = page_bytes, heap_size = heap_bytes;
    RDCUVD_PLAN plan = estimate;
    int info = use_pipe_info;

    glue.queues = &queues;
    use_pipe_info = 0;
    memset(pipe_blocks, 0, sizeof(pipe_blocks[0]) * 2);
    pipe_blocks[0].kind = RDCU_CAM_RING;
    pipe_blocks[0].bytes = RDCU_CAM_EHCI_USUAL;
    pipe_blocks[1].kind = RDCU_CAM_HEAP;
    pipe_blocks[1].bytes = 64;
    heap_bytes = 8 * 1024 * 1024UL;
    page_runs = 1;
    estimate.FourCC = WINUSB_FCC_MJPG;
    estimate.Speed = RDCU_SPEED_HIGH;
    estimate.Iso = 1;
    estimate.EpInterval = 1;
    estimate.FrameBytes = 38400;
    estimate.FrameAlloc = 42496;
    estimate.PacketBytes = estimate.Payload = 512;
    estimate.Packets = 32;
    estimate.Transfers = 4;                     /* 128 packets */
    estimate.TransferBytes = 16384;
    estimate.QueuedUs = 16000;
    page_bytes = 35 * 4096UL;
    CHECK(call(RDCU_FN_CAM_MODES, 1, 0, sizeof(buf)) == RDCU_E_OK &&
          !((const struct rdcu_cammode *)buf)[0].maxsize);
    page_bytes = 36 * 4096UL;
    CHECK(call(RDCU_FN_CAM_MODES, 1, 0, sizeof(buf)) == RDCU_E_OK &&
          ((const struct rdcu_cammode *)buf)[0].maxsize);
    /* A batch the ring cannot hold is not listed, whatever is free. */
    page_bytes = 128 * 4096UL;
    estimate.Transfers = 6;                     /* 192 packets */
    estimate.QueuedUs = 24000;
    CHECK(call(RDCU_FN_CAM_MODES, 1, 0, sizeof(buf)) == RDCU_E_OK &&
          !((const struct rdcu_cammode *)buf)[0].maxsize);
    glue.queues = was;
    pipe_blocks[0] = ring;
    pipe_blocks[1] = other;
    page_runs = runs;
    page_bytes = size;
    heap_bytes = heap_size;
    estimate = plan;
    use_pipe_info = info;
}

static void shipped_pool(void)
{
    static const ULONG packet_bytes[] = {512, 1024, 3072, 1024, 2048};
    static const ULONG packets[] = {64, 64, 21, 64, 32};
    static const ULONG transfers[] = {15, 15, 29, 15, 29};
    static const ULONG queued[] = {120000, 120000, 76125, 120000, 116000};
    static const unsigned hcs[] = {RDCU_CAM_HC_EHCI, RDCU_CAM_HC_XHCI};
    /* The least heap on EHCI and on xHCI, with the largest pool's pages and
       with the default's, each to the block's 16 bytes; YUY2 640 x 480 has
       none. */
    static const ULONG least_heap[2][2][5] = {
        {{686368, 540208, 0, 506416, 1269040},
         {686368, 540208, 0, 506416, 2907840}},
        {{732864, 586704, 0, 552912, 1250144},
         {732864, 586704, 0, 552912, 2757840}}
    };
    unsigned mode, pool, hc, before;
    char pool_line[100];
    use_pipe_info = 1;
    shipped = 1;
    sprintf(pool_line, RDCU_CAM_LOG_POOL, (ULONG)RDCU_POOL_MAX_KB);
    pipe_info.IntervalUframes = 1;
    pipe_info.MaxPackets = 2000;
    pipe_info.Lead = 4;
    for (mode = 0; mode < 5; ++mode) {
        CHECK(uvc_plan(mode, &estimate) == RDCUCL_OK && estimate.Iso);
        CHECK(estimate.PacketBytes == packet_bytes[mode] && estimate.Packets == packets[mode]);
        CHECK(estimate.Transfers == transfers[mode] && estimate.QueuedUs == queued[mode]);
        actual = estimate;
        pipe_info.MaxPacketBytes = estimate.PacketBytes;
        for (hc = 0; hc < 2; ++hc) for (pool = 0; pool < 2; ++pool) {
            ULONG least = least_heap[hc][pool][mode];
            ULONG heap_size = pool ? DEFAULT_HEAP : SHIPPED_HEAP;
            int fits = least && least <= heap_size;
            shipped_hc = hcs[hc];
            CHECK(fits == (mode != 2 && !(mode == 4 && pool)));
            shipped_heap_bytes = heap_size;
            shipped_pages = pool ? DEFAULT_PAGES : SHIPPED_PAGES;
            CHECK(heap_size + shipped_pages * 4096 == (pool ? 3840UL : RDCU_POOL_MAX_KB) * 1024UL);
            CHECK(uvc_offered() == fits);
            logged[0] = 0;
            before = start_count;
            if (fits) {
                CHECK(call(RDCU_FN_CAM_START, 1, 0, 0) == RDCU_E_OK && start_count == before + 1);
                CHECK(!logged[0] && call(RDCU_FN_CAM_STOP, 1, 0, 0) == RDCU_E_OK);
            } else {
                /* The core's allocations decide the pool, and the check after
                   the probe the timing. The line names the reason. */
                no_room = mode != 2;
                CHECK(call(RDCU_FN_CAM_START, 1, 0, 0) == (mode == 2 ? RDCU_E_UNSUPPORTED : RDCU_E_SMALL));
                CHECK(start_count == before + 1);
                CHECK(!strcmp(logged, mode == 2 ? RDCU_CAM_LOG_TIMING : pool_line));
                if (mode != 2) {
                    /* The pool in use is the largest: no size to ask for. */
                    glue.pool_kb = RDCU_POOL_MAX_KB;
                    CHECK(call(RDCU_FN_CAM_START, 1, 0, 0) == RDCU_E_SMALL);
                    CHECK(!strcmp(logged, RDCU_CAM_LOG_POOL_MOST));
                    glue.pool_kb = RDCU_POOL_MAX_KB - 4;
                    CHECK(call(RDCU_FN_CAM_START, 1, 0, 0) == RDCU_E_SMALL);
                    CHECK(!strcmp(logged, pool_line));
                }
                no_room = 0;
                if (mode != 2) {
                    CHECK(call(RDCU_FN_CAM_START, 1, 0, 0) == RDCU_E_OK);
                    CHECK(call(RDCU_FN_CAM_STOP, 1, 0, 0) == RDCU_E_OK);
                }
            }
            if (least) {
                shipped_heap_bytes = least;
                CHECK(uvc_offered());
                shipped_heap_bytes = least - 16;
                CHECK(!uvc_offered());
            }
        }
    }
    /* EHCI's 64 pages of descriptors, then 240 of bounce buffers, which may
       take the 50 the deep queue sees left free; all buffers in an ample
       heap. xHCI's ring is one run of 10, and the first bounce buffer starts
       at the next 64 KB line, 6 pages on. */
    CHECK(uvc_plan(1, &estimate) == RDCUCL_OK);
    actual = estimate;
    pipe_info.MaxPacketBytes = estimate.PacketBytes;
    shipped_heap_bytes = SHIPPED_HEAP;
    shipped_hc = RDCU_CAM_HC_EHCI;
    shipped_pages = 64 + 240;
    CHECK(uvc_offered());
    --shipped_pages;
    CHECK(!uvc_offered());
    shipped_hc = RDCU_CAM_HC_XHCI;
    shipped_pages = 16 + 240;
    CHECK(uvc_offered());
    --shipped_pages;
    CHECK(!uvc_offered());
    /* At 1 ms EHCI's usual ring of 128 packets, from the core's own DMA pool,
       is queue enough:
       the mode stays where the deep one's reserve does not fit. At 500 us
       it is not. */
    shipped_hc = RDCU_CAM_HC_EHCI;
    CHECK(uvc_plan(1, &estimate) == RDCUCL_OK);
    estimate.FourCC = WINUSB_FCC_MJPG;
    estimate.EpInterval = 4;
    estimate.Transfers = 6;
    estimate.Packets = 32;
    estimate.TransferBytes = 4096;
    estimate.QueuedUs = 192000;
    shipped_heap_bytes = SHIPPED_HEAP;
    shipped_pages = 6;
    CHECK(uvc_offered());
    --shipped_pages;
    CHECK(!uvc_offered());
    estimate.EpInterval = 3;
    shipped_pages = 21 + 50;
    CHECK(uvc_offered());
    --shipped_pages;
    CHECK(!uvc_offered());
    /* To the block: three frames, 5,440 of ring, 128 of pipe, 4,096 of slots,
       208 of spare, six buffers, and a request and a list for each. */
    ++shipped_pages;
    estimate.FrameBytes = 55904UL;
    estimate.FrameAlloc = 60000UL;
    shipped_heap_bytes = 3 * 60016UL + 5456 + 128 + 4096 + 208 + 6 * 4112UL + 6 * (208 + 400UL);
    CHECK(uvc_offered());
    shipped_heap_bytes -= 16;
    CHECK(!uvc_offered());
    /* A start whose pipe got the usual queue for want of pages says the pool. */
    CHECK(uvc_plan(1, &estimate) == RDCUCL_OK);
    actual = estimate;
    actual.EpInterval = 1;
    shipped_heap_bytes = SHIPPED_HEAP;
    shipped_pages = SHIPPED_PAGES;
    pipe_info.MaxPackets = 128;
    logged[0] = 0;
    CHECK(call(RDCU_FN_CAM_START, 1, 0, 0) == RDCU_E_SMALL && !strcmp(logged, pool_line));
    /* xHCI has other reasons for its usual queue: the pool is named only
       where the estimate had found it short, 9 KB below the ring here. */
    shipped_hc = RDCU_CAM_HC_XHCI;
    pipe_info.MaxPackets = 254;
    for (hc = 0; hc < 2; ++hc) {
        shipped_pages = hc ? SHIPPED_PAGES : 4;
        logged[0] = 0;
        CHECK(uvc_offered() == (int)hc);
        CHECK(call(RDCU_FN_CAM_START, 1, 0, 0) == (hc ? RDCU_E_UNSUPPORTED : RDCU_E_SMALL));
        CHECK(hc ? strstr(logged, "granted 31 ms") != NULL : !strcmp(logged, pool_line));
    }
    /* A queue short of its own is the timing's, whatever the pool. */
    pipe_info.MaxPackets = 2000;
    shipped_pages = 4;
    actual.Transfers /= 2;
    CHECK(call(RDCU_FN_CAM_START, 1, 0, 0) == RDCU_E_UNSUPPORTED && !strcmp(logged, RDCU_CAM_LOG_TIMING));
    shipped = 0;
    shipped_heap_bytes = SHIPPED_HEAP;
}

/* A size refused at the camera's own rate is served at the next rate the
   camera lists that fits, and refused where none does. 320 by 240 in YUY2:
   15 transfers of 64 packets, 240 DMA pages at 1,024 bytes a microframe and
   120 at 512. */
static void lower_rates(void)
{
    const struct rdcu_cammode *m = (const struct rdcu_cammode *)buf;
    char pool_line[100];

    sprintf(pool_line, RDCU_CAM_LOG_POOL, (ULONG)RDCU_POOL_MAX_KB);
    shipped = 1;
    shipped_hc = RDCU_CAM_HC_EHCI;
    shipped_heap_bytes = SHIPPED_HEAP;
    pipe_info.IntervalUframes = 1;
    pipe_info.Lead = 4;
    pipe_info.MaxPackets = 2000;
    pipe_info.MaxPacketBytes = 1024;
    memset(&estimate, 0, sizeof(estimate));
    estimate.FourCC = WINUSB_FCC_YUY2;
    estimate.Width = 320;
    estimate.Height = 240;
    estimate.Speed = RDCU_SPEED_HIGH;
    estimate.EpInterval = 1;
    estimate.Iso = 1;
    estimate.Frames = 3;
    estimate.FrameBytes = 153600UL;
    estimate.FrameAlloc = 153600UL + 4096;
    estimate.Packets = 64;
    estimate.Transfers = 15;
    estimate.QueuedUs = 120000UL;
    actual = estimate;
    by_rate = 1;
    rates[0] = 333333;
    rates[1] = 666666;
    nrates = 2;
    /* The full rate where it fits. */
    shipped_pages = SHIPPED_PAGES;
    CHECK(call(RDCU_FN_CAM_MODES, 1, 0, sizeof(buf)) == RDCU_E_OK &&
          m[0].maxsize && m[0].interval == 333333);
    CHECK(call(RDCU_FN_CAM_START, 1, 0, 0) == RDCU_E_OK && last_interval == 333333);
    CHECK(call(RDCU_FN_CAM_STOP, 1, 0, 0) == RDCU_E_OK);
    /* 200 pages: 30 refused, 15 listed and taken, and nothing logged. */
    shipped_pages = 200;
    CHECK(call(RDCU_FN_CAM_MODES, 1, 0, sizeof(buf)) == RDCU_E_OK &&
          m[0].maxsize && m[0].interval == 666666);
    logged[0] = 0;
    CHECK(call(RDCU_FN_CAM_START, 1, 0, 0) == RDCU_E_OK && last_interval == 666666 && !logged[0]);
    CHECK(call(RDCU_FN_CAM_STOP, 1, 0, 0) == RDCU_E_OK);
    /* Where the estimate refuses 30 the start takes the listed rate, though the
       camera's own answer at 30 might have fitted. */
    by_rate = 2;
    CHECK(call(RDCU_FN_CAM_START, 1, 0, 0) == RDCU_E_OK && last_interval == 666666);
    CHECK(call(RDCU_FN_CAM_STOP, 1, 0, 0) == RDCU_E_OK);
    by_rate = 1;
    /* One rate only: refused as before, the mode listed at its own rate. */
    nrates = 1;
    CHECK(call(RDCU_FN_CAM_MODES, 1, 0, sizeof(buf)) == RDCU_E_OK &&
          !m[0].maxsize && m[0].interval == 333333);
    logged[0] = 0;
    CHECK(call(RDCU_FN_CAM_START, 1, 0, 0) == RDCU_E_SMALL && !strcmp(logged, pool_line));
    /* A range lists its least, its default and its most: the first that fits. */
    rates[1] = 500000;
    rates[2] = 2000000UL;
    nrates = 3;
    CHECK(call(RDCU_FN_CAM_MODES, 1, 0, sizeof(buf)) == RDCU_E_OK &&
          m[0].maxsize && m[0].interval == 2000000UL);
    CHECK(call(RDCU_FN_CAM_START, 1, 0, 0) == RDCU_E_OK && last_interval == 2000000UL);
    CHECK(call(RDCU_FN_CAM_STOP, 1, 0, 0) == RDCU_E_OK);
    /* None fits: every rate tried, then refused. */
    shipped_pages = 60;
    nrates = 2;
    rates[1] = 666666;
    CHECK(call(RDCU_FN_CAM_MODES, 1, 0, sizeof(buf)) == RDCU_E_OK &&
          !m[0].maxsize && m[0].interval == 333333);
    start_count = 0;
    CHECK(call(RDCU_FN_CAM_START, 1, 0, 0) == RDCU_E_SMALL && start_count == 2);
    by_rate = 0;
    rates[0] = 333333;
    nrates = 1;
    shipped = 0;
}

int rdcu_cam_model(void)
{
    struct RdcuClInst a, b, c;
    const struct rdcu_camdev *devs = (const struct rdcu_camdev *)buf;
    const struct rdcu_cammode *modes = (const struct rdcu_cammode *)buf;
    const struct rdcu_frame *frame = (const struct rdcu_frame *)buf;
    memset(&a, 0, sizeof(a));
    memset(&b, 0, sizeof(b));
    memset(&c, 0, sizeof(c));
    a.name = c.name = "Camera A";
    b.name = "Camera B";
    glue.ops = &ops;
    glue.clock = clock_ms;
    glue.pool_max_kb = RDCU_POOL_MAX_KB;
    rdcu_api_camera = &glue;
    CHECK(call(RDCU_FN_CAM_DEVS, 0, 0, sizeof(buf)) == RDCU_E_NODEV);
    CHECK(rdcu_cam_attach(&glue, &b, 31) == RDCU_E_OK);
    CHECK(rdcu_cam_attach(&glue, &a, 32) == RDCU_E_OK);
    rdcu_cam_detach(&glue, &a);
    rdcu_cam_detach(&glue, &b);
    CHECK(rdcu_cam_attach(&glue, &c, 33) == RDCU_E_OK);
    CHECK(call(RDCU_FN_CAM_DEVS, 0, 0, 139) == RDCU_E_SMALL);
    CHECK(req.retlen == 140 && buf[0] == 0xA5 && buf[139] == 0xA5);
    CHECK(call(RDCU_FN_CAM_DEVS, 0, 0, 140) == RDCU_E_OK && req.retlen == 140);
    CHECK(devs[0].id == 0 && devs[0].gone && devs[0].usbdev == 0);
    CHECK(devs[1].id == 1 && !devs[1].gone && devs[1].usbdev == 33);
    CHECK(devs[1].nmodes == 2 && !strcmp(devs[1].name, a.name));
    CHECK(call(RDCU_FN_CAM_MODES, 1, 0, 31) == RDCU_E_SMALL &&
          req.retlen == 2 * sizeof(struct rdcu_cammode) && buf[0] == 0xA5);

    estimate.FourCC = WINUSB_FCC_YUY2;
    estimate.FrameBytes = 153600;
    estimate.FrameAlloc = 157696;
    estimate.Frames = 3;
    estimate.Iso = 1;
    estimate.Transfers = 12;
    estimate.TransferBytes = 1024;
    estimate.QueuedUs = 95000;
    lead = 1000;
    submit = 1000;
    heap_runs = 1;
    heap_bytes = 65536;
    page_runs = 1;
    page_bytes = 512 * 1024UL;
    entries = 3;
    pipe_blocks[0].kind = RDCU_CAM_HEAP;
    pipe_blocks[0].bytes = 512;
    pipe_blocks[1].kind = RDCU_CAM_DMA;
    pipe_blocks[1].bytes = 4097;
    pipe_blocks[1].align = 4096;
    CHECK(call(RDCU_FN_CAM_MODES, 1, 0, sizeof(buf)) == RDCU_E_OK);
    CHECK(req.retlen == 32 && modes[0].maxsize == 0 && modes[1].maxsize == 153600);
    CHECK(modes[0].interval == 333333 && modes[0].type == RDCU_CAM_YUY2 &&
          modes[1].fmt == 1 && modes[1].type == RDCU_CAM_MJPEG && !modes[1].rsv);
    estimate.QueuedUs -= 125;
    CHECK(call(RDCU_FN_CAM_MODES, 1, 0, sizeof(buf)) == RDCU_E_OK && !modes[0].maxsize);
    actual = estimate;
    CHECK(call(RDCU_FN_CAM_START, 1, 0, 0) == RDCU_E_UNSUPPORTED && c.starts == 1);
    CHECK(strstr(logged, "/RTC"));
    estimate.QueuedUs += 250;
    CHECK(call(RDCU_FN_CAM_MODES, 1, 0, sizeof(buf)) == RDCU_E_OK && modes[0].maxsize);
    heap_runs = 0;
    CHECK(call(RDCU_FN_CAM_MODES, 1, 0, sizeof(buf)) == RDCU_E_OK && !modes[1].maxsize);
    heap_runs = 1;
    heap_bytes = 13520;
    pipe_blocks[0].bytes = 14000;
    CHECK(call(RDCU_FN_CAM_MODES, 1, 0, sizeof(buf)) == RDCU_E_OK && !modes[1].maxsize);
    heap_bytes = 65536;
    pipe_blocks[0].bytes = 512;
    page_runs = 4;
    page_bytes = 128 * 1024UL;
    CHECK(call(RDCU_FN_CAM_MODES, 1, 0, sizeof(buf)) == RDCU_E_OK && !modes[0].maxsize);
    page_runs = 1;
    page_bytes = 512 * 1024UL;
    entries = 2;
    CHECK(call(RDCU_FN_CAM_MODES, 1, 0, sizeof(buf)) == RDCU_E_OK && !modes[0].maxsize);
    /* A mode whose descriptor states no size is listed with the planned one. */
    advertised = 0;
    entries = 3;
    CHECK(call(RDCU_FN_CAM_MODES, 1, 0, sizeof(buf)) == RDCU_E_OK && modes[0].maxsize == estimate.FrameBytes);
    advertised = 153600;
    entries = 3;
    heap_bytes = 512 * 1024UL;
    pipe_blocks[1].align = 16384;
    page_bytes = 16384;
    CHECK(call(RDCU_FN_CAM_MODES, 1, 0, sizeof(buf)) == RDCU_E_OK && !modes[0].maxsize);
    page_bytes = 20480;
    CHECK(call(RDCU_FN_CAM_MODES, 1, 0, sizeof(buf)) == RDCU_E_OK && modes[0].maxsize);
    pipe_blocks[1].align = 4096;
    pipe_blocks[1].boundary = 8192;
    page_bytes = 8192;
    CHECK(call(RDCU_FN_CAM_MODES, 1, 0, sizeof(buf)) == RDCU_E_OK && !modes[0].maxsize);
    page_bytes = 12288;
    CHECK(call(RDCU_FN_CAM_MODES, 1, 0, sizeof(buf)) == RDCU_E_OK && modes[0].maxsize);
    pipe_blocks[1].boundary = 0;
    /* A large block leaves the pages a run of 16: with that and 18 pages in
       smaller runs the frames come from the heap, and the 16-page transfer
       has its run. */
    {
        RDCUVD_PLAN kept = estimate;
        estimate.FrameBytes = 61440;
        estimate.FrameAlloc = 65536;
        heap_bytes = 3 * 65552UL + 24576;
        pipe_blocks[1].bytes = 65536;
        entries = 64;
        page_runs = 4;
        page_bytes = 6 * 4096UL;
        first_bytes = 65536;
        CHECK(call(RDCU_FN_CAM_MODES, 1, 0, sizeof(buf)) == RDCU_E_OK && modes[0].maxsize);
        /* A block no run holds comes from the heap whatever it leaves. */
        estimate.FrameAlloc = 65537;
        heap_bytes = 3 * 65568UL + 24576;
        CHECK(call(RDCU_FN_CAM_MODES, 1, 0, sizeof(buf)) == RDCU_E_OK && modes[0].maxsize);
        /* Two runs that hold the block: only the first is taken from, so the
           other is left and the first frame leaves the heap to the pipe. */
        estimate.FrameAlloc = 65536;
        page_runs = 2;
        page_bytes = 20 * 4096UL;
        pipe_blocks[1].bytes = 4096;
        pipe_blocks[0].bytes = 40000;
        heap_bytes = 3 * 65552UL + 24576;
        CHECK(call(RDCU_FN_CAM_MODES, 1, 0, sizeof(buf)) == RDCU_E_OK && modes[0].maxsize);
        pipe_blocks[0].bytes = 512;
        first_bytes = 0;
        page_runs = 1;
        entries = 3;
        pipe_blocks[1].bytes = 4097;
        estimate = kept;
    }
    heap_bytes = 65536;
    page_bytes = 512 * 1024UL;
    actual = estimate;
    actual.Transfers = 4;
    actual.QueuedUs = 32000;
    CHECK(call(RDCU_FN_CAM_START, 1, 0, 0) == RDCU_E_UNSUPPORTED && c.starts == 2);
    actual = estimate;
    actual.FrameAlloc = 196608;
    CHECK(call(RDCU_FN_CAM_START, 1, 0, 0) == RDCU_E_SMALL && c.starts == 3);
    actual = estimate;
    CHECK(call(RDCU_FN_CAM_START, 1, 0, 0) == RDCU_E_OK && c.starts == 4);
    /* A plan refused for its packet's size is started all the same; one for
       a camera that is gone, or whose format is not served, is not. */
    preview_status = RDCUCL_E_NOBW;
    CHECK(call(RDCU_FN_CAM_START, 1, 0, 0) == RDCU_E_OK && c.starts == 5);
    CHECK(call(RDCU_FN_CAM_STOP, 1, 0, 0) == RDCU_E_OK);
    /* A pipe refused for its transfer's size names the timing, a wrong
       answer to the probe does not. */
    core_refusal = RDCUCL_E_NOBW;
    logged[0] = 0;
    CHECK(call(RDCU_FN_CAM_START, 1, 0, 0) == RDCU_E_UNSUPPORTED && c.starts == 6);
    CHECK(!strcmp(logged, RDCU_CAM_LOG_TIMING));
    core_refusal = RDCUCL_E_PARAM;
    logged[0] = 0;
    CHECK(call(RDCU_FN_CAM_START, 1, 0, 0) == RDCU_E_BADARG && c.starts == 7);
    CHECK(!logged[0]);
    core_refusal = RDCUCL_OK;
    preview_status = RDCUCL_E_NOT_SUPPLIED;
    CHECK(call(RDCU_FN_CAM_START, 1, 0, 0) == RDCU_E_UNSUPPORTED && c.starts == 7);
    preview_status = RDCUCL_OK;
    CHECK(call(RDCU_FN_CAM_START, 1, 0, 0) == RDCU_E_OK && c.starts == 8);
    CHECK(call(RDCU_FN_CAM_DEVS, 0, 0, sizeof(buf)) == RDCU_E_OK && devs[1].active == 1);

    c.ready = 1;
    CHECK(call(RDCU_FN_CAM_FRAME, 1, 0, 15) == RDCU_E_SMALL && c.ready);
    CHECK(call(RDCU_FN_CAM_FRAME, 1, 0, 18) == RDCU_E_OK && req.retlen == 18);
    CHECK(frame->seq == 8 && frame->size == 6 && frame->w == 320 &&
          frame->h == 240 && frame->type == RDCU_CAM_YUY2 && !frame->rsv[2]);
    CHECK(buf[16] == 1 && buf[17] == 2 && buf[18] == 0xA5);
    CHECK(call(RDCU_FN_CAM_FRAME, 1, 2, 1) == RDCU_E_OK && req.retlen == 1 && buf[0] == 3);
    CHECK(call(RDCU_FN_CAM_FRAME, 1, 0, 18) == RDCU_E_BUSY && !c.held &&
          !req.retlen && buf[0] == 0xA5);
    CHECK(call(RDCU_FN_CAM_FRAME, 1, 3, 8) == RDCU_E_BUSY);
    c.ready = 1;
    CHECK(call(RDCU_FN_CAM_FRAME, 1, 0, 18) == RDCU_E_OK);
    CHECK(call(RDCU_FN_CAM_FRAME, 1, 2, 8) == RDCU_E_OK && req.retlen == 4 &&
          buf[0] == 3 && buf[3] == 6 && buf[4] == 0xA5 && !c.held);
    /* The reader's length is held to the end of its real-mode segment and of the first megabyte. */
    c.ready = 1;
    far_buf = 0x9000FF00UL;
    CHECK(call(RDCU_FN_CAM_FRAME, 1, 0, 614400UL) == RDCU_E_OK && seen_size == 240UL);
    prime(&c);
    far_buf = 0x9000FF00UL;
    CHECK(call(RDCU_FN_CAM_FRAME, 1, 2, 614400UL) == RDCU_E_OK && seen_size == 256UL);
    prime(&c);
    far_buf = 0x90000000UL;
    CHECK(call(RDCU_FN_CAM_FRAME, 1, 2, 614400UL) == RDCU_E_OK && seen_size == 0x10000UL);
    prime(&c);
    far_buf = 0x9000FF00UL;
    CHECK(call(RDCU_FN_CAM_FRAME, 1, 2, 100) == RDCU_E_OK && seen_size == 100UL);
    prime(&c);
    far_buf = 0xFFF00000UL;
    CHECK(call(RDCU_FN_CAM_FRAME, 1, 2, 614400UL) == RDCU_E_OK && seen_size == 0x100UL);
    seen_size = 0;
    far_buf = 0x9000FFF8UL;
    CHECK(call(RDCU_FN_CAM_FRAME, 1, 0, 614400UL) == RDCU_E_SMALL && !seen_size &&
          req.retlen == sizeof(struct rdcu_frame));
    far_buf = 0xFFFF0010UL;
    CHECK(call(RDCU_FN_CAM_FRAME, 1, 0, 614400UL) == RDCU_E_SMALL && !seen_size);
    far_buf = 0xFFFF0020UL;
    CHECK(call(RDCU_FN_CAM_FRAME, 1, 0, 614400UL) == RDCU_E_SMALL && !seen_size);
    c.read_status = RDCUCL_E_STALL;
    CHECK(call(RDCU_FN_CAM_FRAME, 1, 0, 18) == RDCU_E_USBSTALL && !req.retlen);
    c.stop_status = RDCUCL_E_BUSY;
    CHECK(call(RDCU_FN_CAM_STOP, 1, 0, 0) == RDCU_E_BUSY);
    CHECK(call(RDCU_FN_CAM_FRAME, 1, 0, 18) == RDCU_E_NODEV);
    CHECK(call(RDCU_FN_CAM_START, 1, 0, 0) == RDCU_E_BUSY);
    c.stop_status = RDCUCL_OK;
    CHECK(call(RDCU_FN_CAM_STOP, 1, 0, 0) == RDCU_E_OK);
    CHECK(call(RDCU_FN_CAM_FRAME, 1, 0, 18) == RDCU_E_NODEV);
    reserved = 12;
    actual.Transfers = 11;
    CHECK(call(RDCU_FN_CAM_START, 1, 0, 0) == RDCU_E_SMALL && !c.streaming);
    actual.Transfers = reserved;
    CHECK(call(RDCU_FN_CAM_START, 1, 0, 0) == RDCU_E_OK);
    actual.Iso = 0;
    CHECK(call(RDCU_FN_CAM_START, 1, 1, 0) == RDCU_E_OK);
    CHECK(call(RDCU_FN_CAM_DEVS, 0, 0, sizeof(buf)) == RDCU_E_OK && devs[1].active == 2);
    now = 9999;
    rdcu_cam_service(&glue, 0);
    CHECK(c.streaming);
    c.read_status = RDCUCL_E_BUSY;
    read_delay = 12000;
    CHECK(call(RDCU_FN_CAM_FRAME, 1, 4, 18) == RDCU_E_BUSY);
    read_delay = 0;
    now += 9999;
    CHECK(call(RDCU_FN_CAM_DEVS, 0, 0, sizeof(buf)) == RDCU_E_OK);
    CHECK(call(RDCU_FN_CAM_MODES, 1, 0, sizeof(buf)) == RDCU_E_OK);
    rdcu_cam_service(&glue, 0);
    CHECK(c.streaming);
    ++now;
    rdcu_cam_service(&glue, 0);
    CHECK(strstr(logged, "10 seconds"));
    CHECK(!c.streaming && call(RDCU_FN_CAM_FRAME, 1, 0, 18) == RDCU_E_NODEV);

    now = 0xFFFFFF00UL;
    CHECK(call(RDCU_FN_CAM_START, 1, 1, 0) == RDCU_E_OK);
    now += 10000UL;
    rdcu_cam_service(&glue, 0);
    CHECK(!c.streaming);
    CHECK(call(RDCU_FN_CAM_START, 1, 1, 0) == RDCU_E_OK);
    rdcu_cam_service(&glue, 1);
    CHECK(!c.streaming);
    /* A stop the core refuses is tried again after another interval, not on every pass. */
    CHECK(call(RDCU_FN_CAM_START, 1, 1, 0) == RDCU_E_OK);
    c.stop_status = RDCUCL_E_BUSY;
    stop_calls = 0;
    now += 10000UL;
    rdcu_cam_service(&glue, 0);
    CHECK(stop_calls == 1 && c.streaming);
    rdcu_cam_service(&glue, 0);
    now += 9999UL;
    rdcu_cam_service(&glue, 0);
    CHECK(stop_calls == 1);
    ++now;
    rdcu_cam_service(&glue, 0);
    CHECK(stop_calls == 2);
    c.stop_status = RDCUCL_OK;
    now += 10000UL;
    rdcu_cam_service(&glue, 0);
    CHECK(stop_calls == 3 && !c.streaming);
    rdcu_cam_service(&glue, 0);
    CHECK(stop_calls == 3);
    deep_queues();
    shipped_pool();
    lower_rates();
    usual_ring();                   /* last: it leaves the planner's times set */
    rdcu_cam_detach(&glue, &c);
    CHECK(call(RDCU_FN_CAM_DEVS, 0, 0, sizeof(buf)) == RDCU_E_OK &&
          devs[1].gone && !devs[1].active);
    rdcu_api_camera = NULL;
    printf("Camera glue: %u checks, %u failures\n", checks, failures);
    return failures != 0;
}
