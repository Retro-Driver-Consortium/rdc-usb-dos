
/* Camera programming interface and stream admission (record 0036, step C2). */
#include "rdcucamp.h"

/* The host and programming interface have separate status codes. */
#undef RDCU_E_IO
#undef RDCU_E_BUSY
#include "rdcucamg.h"
#include "rdcuclch.h"

#define CAM_LATENESS_US RDCU_CAM_LATENESS_US
#define CAM_PAGE 4096UL
#define CAM_CLASS_MIN 65536UL
#define CAM_HEAP_HEADER 16UL
#define CAM_ULONG_MAX 0xFFFFFFFFUL

#ifndef RDCU_CAM_AS_PART         /* the DOS image's base holds it (rdcucambb.c) */
struct rdcu_cam_glue *rdcu_api_camera;
#endif

static void name_copy(char *out, const char *name, unsigned size)
{
    unsigned i = 0;
    while (i < size && name[i]) {
        out[i] = name[i];
        ++i;
    }
    out[i] = 0;
}

static int same_name(const char *a, const char *b)
{
    while (*a && *a == *b) {
        ++a;
        ++b;
    }
    return *a == *b;
}

static unsigned short status(RDCUCL_STATUS rc)
{
    switch (rc) {
    case RDCUCL_OK: return RDCU_E_OK;
    case RDCUCL_E_GONE:
    case RDCUCL_E_HANDBACK_GONE: return RDCU_E_NODEV;
    case RDCUCL_E_BUSY:
    case RDCUCL_E_REFUSED: return RDCU_E_BUSY;
    case RDCUCL_E_NOMEM: return RDCU_E_SMALL;
    case RDCUCL_E_PARAM: return RDCU_E_BADARG;
    case RDCUCL_E_STALL: return RDCU_E_USBSTALL;
    case RDCUCL_E_TIMEOUT: return RDCU_E_XFERTIMEOUT;
    case RDCUCL_E_CANCELLED: return RDCU_E_XFERCANCEL;
    case RDCUCL_E_NOBW:         /* the log names the time or the grant */
    case RDCUCL_E_NOT_SUPPLIED: return RDCU_E_UNSUPPORTED;
    default: return RDCU_E_IO;
    }
}

static UCHAR cam_type(ULONG fourcc)
{
    switch (fourcc) {
    case WINUSB_FCC_YUY2: return RDCU_CAM_YUY2;
    case WINUSB_FCC_MJPG: return RDCU_CAM_MJPEG;
    case WINUSB_FCC_NV12: return RDCU_CAM_NV12;
    default: return 0;
    }
}

static int heap_take(struct rdcu_cam_budget *b, ULONG bytes)
{
    ULONG need;
    unsigned i;
    /* Match the DOS heap's header, rounding and minimum remainder. */
    if (!bytes || bytes > CAM_ULONG_MAX - CAM_HEAP_HEADER - 15) return 0;
    need = (bytes + CAM_HEAP_HEADER + 15) & ~15UL;
    for (i = 0; i < b->heap_count; ++i) {
        if (b->heap[i].bytes >= need) {
            b->heap[i].bytes -= need;
            if (b->heap[i].bytes < 2 * CAM_HEAP_HEADER) b->heap[i].bytes = 0;
            return 1;
        }
    }
    return 0;
}

static int pages_take(struct rdcu_cam_budget *b, ULONG bytes, ULONG align, ULONG boundary)
{
    ULONG rounded, mask, prefix, start, end, tail;
    unsigned i, j;
    struct rdcu_cam_run *run;
    if (!bytes || bytes > CAM_ULONG_MAX - (CAM_PAGE - 1)) return 0;
    if (align < CAM_PAGE) align = CAM_PAGE;
    mask = align - 1;
    if ((align & mask) || (boundary && ((boundary & (boundary - 1)) || bytes > boundary)))
        return 0;
    rounded = (bytes + CAM_PAGE - 1) & ~(CAM_PAGE - 1);
    for (i = 0; i < b->page_count; ++i) {
        run = &b->pages[i];
        prefix = (0UL - run->base) & mask;
        if (prefix > run->bytes || rounded > run->bytes - prefix) continue;
        start = run->base + prefix;
        if (boundary) {
            end = start + bytes - 1;
            if ((start ^ end) & ~(boundary - 1)) {
                prefix += boundary - (start & (boundary - 1));
                prefix += (0UL - (run->base + prefix)) & mask;
                if (prefix > run->bytes || rounded > run->bytes - prefix) continue;
                start = run->base + prefix;
            }
        }
        tail = run->bytes - prefix - rounded;
        if (prefix && tail) {
            if (b->page_count == b->page_capacity) return 0;
            for (j = b->page_count; j > i + 1; --j)
                b->pages[j] = b->pages[j - 1];
            ++b->page_count;
            b->pages[i + 1].base = start + rounded;
            b->pages[i + 1].bytes = tail;
            run->bytes = prefix;
        } else if (prefix) {
            run->bytes = prefix;
        } else {
            run->base = start + rounded;
            run->bytes = tail;
        }
        return 1;
    }
    return 0;
}

static ULONG pages_left(const struct rdcu_cam_budget *b)
{
    ULONG left = 0;
    unsigned i;
    for (i = 0; i < b->page_count; ++i) left += b->pages[i].bytes / CAM_PAGE;
    return left;
}

/* Pages taken one by one, wherever they are. */
static int singles_take(struct rdcu_cam_budget *b, ULONG count)
{
    if (pages_left(b) < count) return 0;
    while (count--)
        if (!pages_take(b, CAM_PAGE, CAM_PAGE, 0)) return 0;
    return 1;
}

/* EHCI's ring of so many packets, with `spare` more pages left free. The
   usual one's descriptors come from the core's own DMA pool, which may have
   them, or may have to grow by as many pages: `grown` counts them, so that
   the estimate takes no more than a start finds. */
static int ring_take(struct rdcu_cam_budget *b, ULONG packets, ULONG spare, int grown)
{
    ULONG count = packets == RDCU_CAM_EHCI_USUAL && !grown ? 0 :
                  (packets + RDCU_CAM_EHCI_PAGE - 1) / RDCU_CAM_EHCI_PAGE;
    return pages_left(b) >= count + spare &&
           heap_take(b, RDCU_CAM_EHCI_HEADER + packets * 8) && singles_take(b, count);
}

/* rdcuos.c, dma_keeps_run: the run pages_take gives a block at a page's
   alignment is the first that holds it. */
static int keeps_run(const struct rdcu_cam_budget *b, ULONG count)
{
    ULONG run;
    unsigned i;
    for (i = 0; i < b->page_count; ++i) {
        run = b->pages[i].bytes / CAM_PAGE;
        if (run >= count) {
            run -= count;
            count = CAM_ULONG_MAX;
        }
        if (run >= RDCU_CAM_PAGES_KEEP) return 1;
    }
    return 0;
}

/* rdcuos.c, rdcu_big_alloc: the heap first, but for a large block that would
   leave less than its share for small ones, which tries the pages before
   where it leaves a run of RDCU_CAM_PAGES_KEEP. */
static int class_take(struct rdcu_cam_budget *b, ULONG bytes)
{
    ULONG left = 0;
    unsigned i;
    if (bytes < CAM_CLASS_MIN) return heap_take(b, bytes);
    for (i = 0; i < b->heap_count; ++i) left += b->heap[i].bytes;
    if (left >= bytes && left - bytes >= RDCU_CAM_HEAP_KEEP && heap_take(b, bytes)) return 1;
    if (!keeps_run(b, (bytes + CAM_PAGE - 1) / CAM_PAGE) && heap_take(b, bytes)) return 1;
    if (b->entries && pages_take(b, bytes, CAM_PAGE, 0)) {
        --b->entries;
        return 1;
    }
    return heap_take(b, bytes);
}

/* What the isochronous alternate carries against what the stream needs, at
   the frame interval asked in the preview and the camera's own after the
   probe. An uncompressed
   frame has an exact size (16 bits a pixel for YUY2, 12 for NV12), so its
   frames a second must fit the packets a second; a compressed frame's size is
   a bound, not a rate. In 100 ns units: the frame's bytes x the service
   interval against the packet's bytes x the frame interval. */
static int rate_short(const RDCUVD_PLAN *p)
{
    ULONG exact = (ULONG)p->Width * p->Height, service;
    if (!p->Interval || !exact || exact > 0x1000000UL) return 0;
    if (p->FourCC == WINUSB_FCC_YUY2) exact *= 2;
    else if (p->FourCC == WINUSB_FCC_NV12) exact += (exact + 1) / 2;
    else return 0;
    /* The core's ServiceUs, in 100 ns: at most 10,000 << 15. */
    service = p->Speed >= RDCU_SPEED_HIGH ? 1250UL : 10000UL;
    if (p->EpInterval >= 1 && p->EpInterval <= 16) service <<= p->EpInterval - 1;
    return rdcu_cam_product_above(exact, service, rdcu_cam_image_bytes(p->PacketBytes), p->Interval);
}

static RDCUCL_STATUS admit(struct rdcu_cam_slot *s, const RDCUVD_PLAN *p, int negotiated)
{
    struct rdcu_cam_budget b = { 0 };
    const struct rdcu_cam_block *block;
    ULONG i;
    RDCUCL_STATUS rc;
    if (!p->FrameBytes || p->Frames != 3 || p->FrameAlloc < p->FrameBytes ||
        !p->Transfers || p->Transfers > RDCU_CAM_XFER_MAX || !p->TransferBytes)
        return RDCUCL_E_NOMEM;
    rc = s->glue->ops->budget(s->inst, p, negotiated, &b);
    if (rc != RDCUCL_OK) return rc;
    if (b.reserved_transfers && p->Transfers != b.reserved_transfers)
        return RDCUCL_E_NOMEM;
    if (p->Iso) {
        ULONG queued = negotiated ? b.queued_us : p->QueuedUs;
        ULONG late = s->glue->queues ? s->glue->queues->late_us : CAM_LATENESS_US;
        /* A stream the bus cannot carry is refused with the timing line. After
           the probe the camera has said its payload a service interval
           (dwMaxPayloadTransferSize, UVC 1.5 section 4.3.1.1), and the core took
           the smallest alternate that holds it, or the largest where none does:
           such a payload is refused too. */
        if (p->Payload > p->PacketBytes || rate_short(p)) return RDCUCL_E_NOBW;
        /* Subtract each term to avoid overflow in the comparison. */
        if (queued <= late ||
            queued - late <= b.lead_us ||
            queued - late - b.lead_us <= b.submit_us) {
            /* A grant below what is buffered, where the estimate before the
               start had already found the pool short, is the pool's too. */
            if (b.pool_short || (negotiated && s->pool_short &&
                                 b.max_packets < p->Transfers * p->Packets))
                return RDCUCL_E_NOMEM;
            if (negotiated && b.max_packets <= p->Transfers * p->Packets) {
                s->need_ms = late / 1000 + b.lead_us / 1000 +
                             b.submit_us / 1000 +
                             (b.lead_us % 1000 + b.submit_us % 1000 + 999) / 1000;
                s->granted_ms = queued / 1000;
            }
            return RDCUCL_E_NOBW;
        }
        if (negotiated && p->Packets > b.max_packets) return RDCUCL_E_NOBW;
        /* Every transfer is given at the start: past the grant the core
           refuses one, so a host with shorter times ahead takes the next.
           A grant short for want of pages is the pool's. */
        if (negotiated && s->glue->queues && p->Transfers * p->Packets > b.max_packets)
            return b.pool_short ? RDCUCL_E_NOMEM : RDCUCL_E_NOBW;
    }
    if (b.reserved_transfers)
        /* The stream's blocks are taken: a shorter queue where they left
           less than what must stay free. */
        return s->glue->queues && s->glue->queues->spare && !s->glue->queues->spare() ?
               RDCUCL_E_NOMEM : RDCUCL_OK;
    for (i = 0; i < p->Frames; ++i)
        if (!class_take(&b, p->FrameAlloc)) return RDCUCL_E_NOMEM;
    for (i = 0; i < b.extra_count; ++i) {
        block = &b.extra[i];
        switch (block->kind) {
        case RDCU_CAM_HEAP:
            if (!heap_take(&b, block->bytes)) return RDCUCL_E_NOMEM;
            break;
        case RDCU_CAM_DMA:
            if (!pages_take(&b, block->bytes, block->align, block->boundary))
                return RDCUCL_E_NOMEM;
            break;
        case RDCU_CAM_RING:
            if (!ring_take(&b, block->bytes, block->align, s->glue->queues != NULL)) {
                if (!block->boundary ||
                    !ring_take(&b, block->boundary, 0, s->glue->queues != NULL))
                    return RDCUCL_E_NOMEM;
                /* the usual ring holds these packets, or the start fails */
                if (s->glue->queues && p->Transfers * p->Packets > block->boundary)
                    return RDCUCL_E_NOMEM;
            } else if (s->glue->queues && p->Transfers * p->Packets > block->bytes) {
                return RDCUCL_E_NOBW;           /* as the start refuses it */
            }
            break;
        case RDCU_CAM_CLASS:
            if (!class_take(&b, block->bytes)) return RDCUCL_E_NOMEM;
            break;
        default:
            return RDCUCL_E_PARAM;
        }
    }
    for (i = 0; i < p->Transfers; ++i)
        if (!class_take(&b, p->TransferBytes)) return RDCUCL_E_NOMEM;
    for (i = 0; i < p->Transfers; ++i)
        if ((b.request_bytes && !heap_take(&b, b.request_bytes)) ||
            (b.list_bytes && !heap_take(&b, b.list_bytes)))
            return RDCUCL_E_NOMEM;
    /* A free run of this length must be left, as the start's blocks have to
       leave one (spare). */
    if (s->glue->queues && s->glue->queues->kept_pages) {
        for (i = 0; i < b.page_count; ++i)
            if (b.pages[i].bytes / CAM_PAGE >= s->glue->queues->kept_pages)
                return RDCUCL_OK;
        return RDCUCL_E_NOMEM;
    }
    return RDCUCL_OK;
}

static RDCUCL_STATUS check_plan(PVOID context, const RDCUVD_PLAN *p)
{
    struct rdcu_cam_slot *s = context;
    if (!s->inst) return RDCUCL_E_GONE;
    if (!cam_type(p->FourCC)) return RDCUCL_E_NOT_SUPPLIED;
    s->need_ms = 0;
    return admit(s, p, 1);
}

static void refresh(struct rdcu_cam_slot *s)
{
    unsigned f, n = 0;
    WINUSB_CAMERA *info = &s->glue->info;
    s->glue->ops->info(s->inst, info);
    for (f = 0; f < info->NumFormats && f < WINUSB_VID_FORMATS; ++f)
        if (cam_type(info->Format[f].FourCC))
            n += info->Format[f].NumFrames < WINUSB_VID_FRAMES ?
                 info->Format[f].NumFrames : WINUSB_VID_FRAMES;
    s->dev.nmodes = (UCHAR)n;
}

static const unsigned short one_time[] = { RDCU_CAM_QUEUE_MS, 0 };

/* The video core's settings for a stream queued this long ahead. */
static RDCUCL_STATUS host_cfg(struct rdcu_cam_slot *s, RDCUCL_INST *inst, ULONG queue_ms)
{
    RDCUVD_HOSTCFG cfg = { 0 };
    cfg.QueueMs = queue_ms;
    cfg.Pieces = 1;
    cfg.Plan = check_plan;
    cfg.Context = s;
    /* The preview's limit (rdcu_cam_plan_preview), so Start plans as it. */
    cfg.XferMax = RDCU_CAM_XFER_MAX;
    return s->glue->ops->set_host(inst, &cfg);
}

unsigned short rdcu_cam_attach(struct rdcu_cam_glue *g, RDCUCL_INST *inst, USHORT usbdev)
{
    struct rdcu_cam_slot *s = NULL, *first = NULL;
    struct rdcu_cam_glue *was;
    RDCUCL_STATUS rc;
    char name[sizeof(g->info.Name) + 1];
    unsigned i;
    if (!inst) return RDCU_E_BADARG;
    g->ops->info(inst, &g->info);
    name_copy(name, g->info.Name, sizeof(g->info.Name));
    for (i = 0; i < WINUSB_MAX_CAMS; ++i) {
        struct rdcu_cam_slot *candidate = &g->slots[i];
        if (candidate->inst == inst) return RDCU_E_BUSY;
        if (candidate->inst || candidate->busy) continue;
        if (!first) first = candidate;
        if (!s && candidate->dev.gone && same_name(candidate->dev.name, name))
            s = candidate;
    }
    if (!s) s = first;
    if (!s) return RDCU_E_SMALL;
    was = s->glue;
    s->glue = g;
    rc = host_cfg(s, inst, g->queues ? g->queues->ms[0] : RDCU_CAM_QUEUE_MS);
    if (rc != RDCUCL_OK) {
        s->glue = was;
        return status(rc);
    }
    s->inst = inst;
    s->dev.id = (UCHAR)(s - g->slots);
    s->dev.gone = 0;
    s->dev.usbdev = usbdev;
    s->dev.active = 0;
    for (i = 0; i < sizeof(s->dev.name); ++i) s->dev.name[i] = 0;
    name_copy(s->dev.name, name, sizeof(name) - 1);
    s->stop_status = RDCU_E_OK;
    refresh(s);
    return RDCU_E_OK;
}

void rdcu_cam_detach(struct rdcu_cam_glue *g, RDCUCL_INST *inst)
{
    unsigned i;
    if (!inst) return;
    for (i = 0; i < WINUSB_MAX_CAMS; ++i) {
        struct rdcu_cam_slot *s = &g->slots[i];
        if (s->inst != inst) continue;
        s->inst = NULL;
        s->dev.gone = 1;
        s->dev.active = 0;
        s->dev.usbdev = 0;
        s->stop_status = RDCU_E_OK;
        return;
    }
}

static unsigned short devices(struct rdcu_cam_glue *g, struct rdcu_apireq *r, UCHAR *buf)
{
    struct rdcu_camdev *out = (struct rdcu_camdev *)buf;
    unsigned i, n = 0;
    for (i = 0; i < WINUSB_MAX_CAMS; ++i)
        if (g->slots[i].inst || g->slots[i].dev.gone) ++n;
    if (!n) return RDCU_E_NODEV;
    if (!buf || n > r->buflen / sizeof(*out)) {
        r->retlen = n * sizeof(*out);
        return RDCU_E_SMALL;
    }
    for (i = 0; i < WINUSB_MAX_CAMS; ++i) {
        struct rdcu_cam_slot *s = &g->slots[i];
        if (s->inst) refresh(s);
        if (s->inst || s->dev.gone) *out++ = s->dev;
    }
    r->retlen = n * sizeof(*out);
    return RDCU_E_OK;
}

/* The estimate for one mode. frame_bytes gets the frame's size where the
   mode has one. */
static RDCUCL_STATUS preview_one(struct rdcu_cam_slot *s, const WINUSB_VID_START *in,
                                 ULONG *frame_bytes)
{
    RDCUVD_PLAN plan;
    RDCUCL_STATUS rc = s->glue->ops->preview(s->inst, in, &plan);
    /* The plan refuses a packet past the largest transfer once it has the
       frame's size: the camera may name a smaller one. */
    if (rc == RDCUCL_OK || rc == RDCUCL_E_NOBW) *frame_bytes = plan.FrameBytes;
    return rc == RDCUCL_OK ? admit(s, &plan, 0) : rc;
}

static int no_room(RDCUCL_STATUS rc)
{
    return rc == RDCUCL_E_NOMEM || rc == RDCUCL_E_NOBW;
}

/* The estimate at the longest of the host's times ahead that takes the mode;
   short of memory at any of them is told as that. */
static RDCUCL_STATUS preview(struct rdcu_cam_slot *s, const WINUSB_VID_START *in, ULONG *frame_bytes)
{
    const struct rdcu_cam_queues *q = s->glue->queues;
    const unsigned short *ms = q ? q->ms : one_time;
    RDCUCL_STATUS rc;
    int short_of = 0;
    for (;; ++ms) {
        if (q) rdcu_cam_timing(*ms, q->late_us);
        rc = preview_one(s, in, frame_bytes);
        if (rc == RDCUCL_E_NOMEM) short_of = 1;
        if (!no_room(rc) || !ms[1]) break;
    }
    return rc == RDCUCL_E_NOBW && short_of ? RDCUCL_E_NOMEM : rc;
}

/* A start, at each of the host's times ahead until one has the memory and the
   time. The estimate holds for the listing alone: the probe may choose another
   alternate, payload or frame interval, so every time of a mode that has a
   frame size is left to the allocations and to the check of what the camera
   chose. */
static RDCUCL_STATUS start_stream(struct rdcu_cam_slot *s, const WINUSB_VID_START *in)
{
    const struct rdcu_cam_queues *q = s->glue->queues;
    const unsigned short *ms = q ? q->ms : one_time;
    WINUSB_VID_STATUS result;
    ULONG frame_bytes;
    RDCUCL_STATUS rc = RDCUCL_OK, set, left;
    int short_of = 0;
    for (;; ++ms) {
        if (q) {
            rdcu_cam_timing(*ms, q->late_us);
            set = host_cfg(s, s->inst, *ms);
            if (set != RDCUCL_OK) return set;
        }
        s->need_ms = 0;
        frame_bytes = 0;
        rc = preview_one(s, in, &frame_bytes);
        s->pool_short = rc == RDCUCL_E_NOMEM;
        if (rc == RDCUCL_OK || (no_room(rc) && frame_bytes)) {
            rc = s->glue->ops->start(s->inst, in, &result);
            /* A failed try may have left its pipe, its close refused at a
               reset's gate: the stop closes it, and where that is refused
               too the stop is owed, its refusal is the answer and no other
               try is made, of this rate or another. */
            if (q && s->inst && rc != RDCUCL_OK && rc != RDCUCL_E_KEPT) {
                left = s->glue->ops->stop(s->inst);
                if (s->inst && left != RDCUCL_OK) {
                    s->stop_status = status(left);
                    return left;
                }
            }
        }
        if (rc == RDCUCL_E_NOMEM) short_of = 1;
        if (!s->inst || !no_room(rc) || !ms[1]) break;
    }
    return rc == RDCUCL_E_NOBW && short_of ? RDCUCL_E_NOMEM : rc;
}

static void log_refusal(struct rdcu_cam_slot *s, RDCUCL_STATUS rc)
{
    if (!s->glue->ops->log) return;
    if (rc == RDCUCL_E_NOBW) {
        if (s->need_ms)
            s->glue->ops->log(RDCU_CAM_NOTICE_GRANT, s->need_ms, s->granted_ms);
        else
            s->glue->ops->log(RDCU_CAM_NOTICE_TIME, 0, 0);
    } else if (rc == RDCUCL_E_NOMEM)
        s->glue->ops->log(RDCU_CAM_NOTICE_POOL,
                          s->glue->pool_kb < s->glue->pool_max_kb ? s->glue->pool_max_kb : 0, 0);
}

static unsigned short stop_camera(struct rdcu_cam_slot *s)
{
    RDCUCL_STATUS rc;
    if (!s->dev.active && !s->stop_status) return RDCU_E_OK;
    s->dev.active = 0;
    rc = s->glue->ops->stop(s->inst);
    if (s->inst) s->stop_status = status(rc);
    return s->inst ? s->stop_status : RDCU_E_NODEV;
}

static unsigned short modes(struct rdcu_cam_slot *s, struct rdcu_apireq *r, UCHAR *buf)
{
    const WINUSB_CAMERA *info = &s->glue->info;
    struct rdcu_cammode *out = (struct rdcu_cammode *)buf;
    WINUSB_VID_START in;
    unsigned f, j, k, rates, n = 0;
    unsigned short rc;
    RDCUCL_STATUS core_rc;
    ULONG frame_bytes;
    int listing = r->fn == RDCU_FN_CAM_MODES;
    refresh(s);
    if (listing) {
        if (!buf || s->dev.nmodes > r->buflen / sizeof(*out)) {
            r->retlen = s->dev.nmodes * sizeof(*out);
            return RDCU_E_SMALL;
        }
    } else {
        if (s->stop_status) return s->stop_status;
        if (r->arg1 >= s->dev.nmodes) return RDCU_E_NODEV;
        if (s->dev.active) {
            rc = stop_camera(s);
            if (rc != RDCU_E_OK) return rc;
            refresh(s);
        }
    }
    in.Id = s->dev.id;
    for (f = 0; f < info->NumFormats && f < WINUSB_VID_FORMATS; ++f) {
        const WINUSB_VID_FORMAT *format = &info->Format[f];
        UCHAR type = cam_type(format->FourCC);
        if (!type) continue;
        for (j = 0; j < format->NumFrames && j < WINUSB_VID_FRAMES; ++j, ++n) {
            const WINUSB_VID_FRAME *frame = &format->Frame[j];
            if (!listing && n != r->arg1) continue;
            in.Format = f;
            in.Frame = j;
            /* A size refused for memory or bus room is tried at the next rate
               the camera lists, shortest interval first; a range lists its
               least, default and most. The mode is listed at the first that
               the estimate takes, and at its own where none does. */
            rates = frame->NumIntervals < WINUSB_VID_INTERVALS ?
                    frame->NumIntervals : WINUSB_VID_INTERVALS;
            k = 0;
            if (!listing)       /* the rate the list shows, where the estimate takes one */
                for (; k + 1 < rates; ++k) {
                    in.Interval = frame->Interval[k];
                    if (preview(s, &in, &frame_bytes) == RDCUCL_OK) break;
                }
            if (!listing && k + 1 >= rates) {
                in.Interval = rates ? frame->Interval[k] : 0;
                if (preview(s, &in, &frame_bytes) != RDCUCL_OK) k = 0;
            }
            for (;; ++k) {
                in.Interval = rates ? frame->Interval[k] : 0;
                frame_bytes = 0;
                if (listing) {
                    core_rc = preview(s, &in, &frame_bytes);
                } else {
                    core_rc = start_stream(s, &in);
                    if (!s->inst) return RDCU_E_NODEV;
                    if (core_rc == RDCUCL_OK) {
                        s->dev.active = (UCHAR)(n + 1);
                        if (s->glue->clock) s->last_read = s->glue->clock();
                    }
                    if (core_rc == RDCUCL_E_KEPT) s->stop_status = RDCU_E_IO;
                }
                if (!no_room(core_rc) || k + 1 >= rates) break;
                if (!listing && s->stop_status) break;     /* a stop is owed */
            }
            if (listing) {
                out->fmt = (UCHAR)f;
                out->frame = (UCHAR)j;
                out->type = type;
                out->rsv = 0;
                out->w = frame->Width;
                out->h = frame->Height;
                out->interval = core_rc == RDCUCL_OK ? in.Interval :
                                rates ? frame->Interval[0] : 0;
                out->maxsize = core_rc != RDCUCL_OK ? 0 :
                               frame->MaxFrameSize ? frame->MaxFrameSize : frame_bytes;
                ++out;
                continue;
            }
            log_refusal(s, core_rc);
            return status(core_rc);
        }
    }
    r->retlen = n * sizeof(*out);
    return RDCU_E_OK;
}

/* What the caller's real-mode buffer can hold: to the end of its segment and of the first
   megabyte, whatever length the caller gave. A frame can be larger than either. */
static ULONG real_mode_room(ULONG far_ptr, ULONG buflen)
{
    ULONG first = (far_ptr >> 16) * 16UL + (far_ptr & 0xFFFFUL);
    ULONG room = 0x10000UL - (far_ptr & 0xFFFFUL);
    if (!far_ptr) return buflen;
    if (first >= 0x100000UL) return 0;
    if (room > 0x100000UL - first) room = 0x100000UL - first;
    return buflen < room ? buflen : room;
}

static unsigned short read_piece(struct rdcu_cam_slot *s, struct rdcu_apireq *r, UCHAR *buf)
{
    WINUSB_VID_FRAME_HDR hdr;
    struct rdcu_frame *out = (struct rdcu_frame *)buf;
    ULONG head = r->arg1 ? 0 : sizeof(*out);
    ULONG room = real_mode_room(r->buf, r->buflen);
    LONG got;
    if (!s->dev.active) return RDCU_E_NODEV;
    if (!buf || room < head) {
        r->retlen = head ? sizeof(*out) : 0;   /* a later piece has no fixed need */
        return RDCU_E_SMALL;
    }
    got = s->glue->ops->read_frame(s->inst, r->arg1, buf + head, room - head,
                                 head ? &hdr : NULL);
    if (got < 0) return got == RDCUCL_E_PARAM ? RDCU_E_NODEV : status(got);
    if (head) {
        out->seq = hdr.Sequence;
        out->size = hdr.Bytes;
        out->w = hdr.Width;
        out->h = hdr.Height;
        out->type = cam_type(hdr.FourCC);
        out->rsv[0] = out->rsv[1] = out->rsv[2] = 0;
    }
    r->retlen = head + (ULONG)got;
    return RDCU_E_OK;
}

unsigned short rdcu_cam_call(struct rdcu_cam_glue *g, struct rdcu_apireq *r, UCHAR *buf)
{
    struct rdcu_cam_slot *s;
    unsigned short rc;
    r->retlen = 0;
    if (!g) return RDCU_E_NODEV;
    if (r->fn == RDCU_FN_CAM_DEVS) return devices(g, r, buf);
    if (r->arg0 >= WINUSB_MAX_CAMS) return RDCU_E_NODEV;
    s = &g->slots[r->arg0];
    if (!s->inst)
        return s->dev.gone && r->fn == RDCU_FN_CAM_STOP ? RDCU_E_OK : RDCU_E_NODEV;
    if (s->busy) return RDCU_E_BUSY;
    s->busy = 1;
    switch (r->fn) {
    case RDCU_FN_CAM_MODES:
    case RDCU_FN_CAM_START: rc = modes(s, r, buf); break;
    case RDCU_FN_CAM_STOP: rc = stop_camera(s); break;
    case RDCU_FN_CAM_FRAME:
        rc = read_piece(s, r, buf);
        /* Give the reader the full interval after its reply. */
        if (s->dev.active && s->glue->clock) s->last_read = s->glue->clock();
        break;
    default: rc = RDCU_E_BADFN; break;
    }
    s->busy = 0;
    return rc;
}

void rdcu_cam_service(struct rdcu_cam_glue *g, int stopping)
{
    unsigned i;
    ULONG now;
    /* The video core's work (a stream's recovery after an error or a reset),
       and the detach left owed by a camera pulled out while a call held it:
       no one else runs either. Not at a stop: a recovery would open the stream
       the stop is about to close. */
    if (!stopping) RdcuClChService(&RdcuVdClass);
    now = g->clock();
    for (i = 0; i < WINUSB_MAX_CAMS; ++i) {
        struct rdcu_cam_slot *s = &g->slots[i];
        if (!s->inst || s->busy || (!s->dev.active && !s->stop_status)) continue;
        if (!stopping && now - s->last_read < 10000UL) continue;
        if (!stopping && s->dev.active && g->ops->log)
            g->ops->log(RDCU_CAM_NOTICE_IDLE, 0, 0);
        s->busy = 1;
        /* A stop the core refused is tried again after another interval, not on every pass. */
        if (stop_camera(s) != RDCU_E_OK) s->last_read = now;
        s->busy = 0;
    }
}
