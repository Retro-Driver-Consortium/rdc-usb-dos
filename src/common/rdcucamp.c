/* Camera admission estimates for DOS (design record 0036, question 1034). */
#include <stddef.h>
#include "rdcucamp.h"

/* The host and programming interface have separate status codes. */
#undef RDCU_E_IO
#undef RDCU_E_BUSY
#include "rdcucamg.h"

#define CAM_EST_LEAD_US 4000UL
#define CAM_EST_SUBMIT_US 1000UL
#define CAM_EST_NEED_US (cam_late_us + CAM_EST_LEAD_US + CAM_EST_SUBMIT_US)
/* The video core's own transfer and packet counts (rdcuvdco.c NXFER,
   NPKT_HS and NPKT_FS) and the isochronous alternates it keeps (MAX_ALTS),
   which its header does not export. */
#define CAM_CORE_XFERS 6UL
#define CAM_CORE_PACKETS_HS 32UL
#define CAM_CORE_PACKETS_FS 16UL
#define CAM_CORE_ALTS 16
/* A bulk transfer before the probe: the core takes the camera's payload, any
   size from 2 bytes to 64 KB, so the least. */
#define CAM_BULK_LEAST 2UL

/* The transfer limit this host asks must be one the core keeps unclamped
   (RDCUVD_XFER_CEIL) and no fewer than the six the core starts from. */
typedef char rdcu_cam_xfer_max_[RDCU_CAM_XFER_MAX <= RDCUVD_XFER_CEIL &&
                                RDCU_CAM_XFER_MAX >= CAM_CORE_XFERS ? 1 : -1];

static ULONG cam_ask_ms = RDCU_CAM_QUEUE_MS;
static ULONG cam_late_us = RDCU_CAM_LATENESS_US;

void rdcu_cam_timing(ULONG queue_ms, ULONG late_us)
{
    cam_ask_ms = queue_ms;
    cam_late_us = late_us;
}

static void cam_run(void *runs, unsigned i, ULONG base, ULONG bytes)
{
    struct rdcu_cam_run *run = (struct rdcu_cam_run *)runs + i;
    run->base = base;
    run->bytes = bytes;
}

/* rdc-usb-function-drivers' video core, rdcuvdco.c IsoTransferLimit and
   IsoTransfers, both static there: the same statements, so the preview
   plans the transfers and packets the core allocates at Start. The
   smallest count from six (or the limit, if lower) whose whole
   milliseconds reach the queue; where even the limit falls short, the
   packets per transfer are doubled while they stay within max_packets,
   and otherwise the limit is taken. */
static ULONG cam_transfer_limit(ULONG xfer_max)
{
    if (xfer_max == 0) return RDCUVD_XFER_MAX;
    return xfer_max > RDCUVD_XFER_CEIL ? RDCUVD_XFER_CEIL : xfer_max;
}

ULONG rdcu_cam_iso_transfers(ULONG queue_ms, ULONG xfer_max, ULONG service_us,
                             ULONG max_packets, ULONG *packets)
{
    ULONG count, span, limit = cam_transfer_limit(xfer_max);
    ULONG minimum = limit < CAM_CORE_XFERS ? limit : CAM_CORE_XFERS;
    if (queue_ms == 0) return minimum;
    for (;;) {
        span = *packets * service_us;
        for (count = minimum; count <= limit; count++) {
            /* Whole milliseconds without overflowing queue_ms * 1000. */
            if (queue_ms <= (span / 1000) * count + (span % 1000) * count / 1000) return count;
        }
        if (*packets > max_packets / 2) return limit;
        *packets *= 2;
    }
}

/* The two products from 16-bit halves. */
int rdcu_cam_product_above(ULONG a, ULONG b, ULONG c, ULONG d)
{
    ULONG hi[2], lo[2], x[2], y[2], i, ll, lh, hl, mid;
    x[0] = a; y[0] = b; x[1] = c; y[1] = d;
    for (i = 0; i < 2; ++i) {
        ll = (x[i] & 0xFFFFUL) * (y[i] & 0xFFFFUL);
        lh = (x[i] & 0xFFFFUL) * (y[i] >> 16);
        hl = (x[i] >> 16) * (y[i] & 0xFFFFUL);
        mid = (ll >> 16) + (lh & 0xFFFFUL) + (hl & 0xFFFFUL);
        lo[i] = (ll & 0xFFFFUL) | (mid << 16);
        hi[i] = (x[i] >> 16) * (y[i] >> 16) + (lh >> 16) + (hl >> 16) + (mid >> 16);
    }
    return hi[0] > hi[1] || (hi[0] == hi[1] && lo[0] > lo[1]);
}

/* UVC 1.5 section 3.7.2: the VC header names the streaming interface.
   The core also accepts a function with a single VS interface and no
   interface in the header. Claim both interfaces before its Attach. */
unsigned rdcu_cam_stream_iface(const UCHAR *vc, const UCHAR *cfg, const UCHAR *end)
{
    const UCHAR *d;
    unsigned vs = 256;
    for (d = vc + vc[0]; end - d >= 2 && d[0] >= 2 && d[0] <= end - d; d += d[0]) {
        if (d[1] == 4) break;
        if (d[1] == 0x24 && d[0] >= 13 && d[2] == 1 && d[11]) {
            vs = d[12];
            break;
        }
    }
    for (d = cfg; end - d >= 2 && d[0] >= 2 && d[0] <= end - d; d += d[0])
        if (d[1] == 4 && d[0] >= 9 && !d[3] && d[5] == 0x0E && d[6] == 2 &&
            (vs == 256 || d[2] == vs))
            return d[2];
    return 256;
}

/* The endpoint the streaming interface's input header names, 0 for none:
   the video core takes no other (rdcuvdco.c ParseStreaming). */
static unsigned cam_stream_endpoint(const UCHAR *d, const UCHAR *end, unsigned vs)
{
    int inside = 0;
    for (; end - d >= 2 && d[0] >= 2 && d[0] <= end - d; d += d[0]) {
        if (d[1] == 4 && d[0] >= 9) inside = d[2] == vs && !d[3];
        else if (inside && d[1] == 0x24 && d[0] >= 13 && d[2] == 1) return d[6];
    }
    return 0;
}

/* The bytes an endpoint carries a service interval as the video core counts
   them (rdcuvdco.c ParseStreaming and IsoBytes), 0 where it leaves the
   endpoint out: reserved bits, or a multiplier its speed or size does not
   allow (USB 2.0, Tables 9-13 and 9-14). */
static ULONG cam_packet_bytes(ULONG speed, const UCHAR *d, const UCHAR *end)
{
    ULONG size = (ULONG)d[4] | (ULONG)d[5] << 8, more = size >> 11 & 3;
    if (size & 0xE000UL || more == 3) return 0;
    size &= 0x7FFUL;
    if (speed == RDCU_SPEED_FULL && more) return 0;
    if (speed == RDCU_SPEED_HIGH && ((more == 1 && size < 513) || (more == 2 && size < 683)))
        return 0;
    if (!size) return 0;
    if (speed >= RDCU_SPEED_SUPER) {
        if (end - d > d[0] && d[d[0]] >= 6 && end - d >= d[0] + d[d[0]] && d[d[0] + 1] == 0x30) {
            more = d[d[0] + 4] | (ULONG)d[d[0] + 5] << 8;
            return more ? more : size * (d[d[0] + 2] + 1UL) * ((d[d[0] + 3] & 3) + 1UL);
        }
        return size;
    }
    return size * (1 + more);
}

/* bInterval's shift: USB 2.0 table 9-13, a reserved value the shortest, as
   the core's ServiceUs. */
static unsigned cam_interval(ULONG interval)
{
    return interval >= 1 && interval <= 16 ? (unsigned)interval - 1 : 0;
}

/* The image bytes of a packet: each payload carries a header of 2 bytes at
   least (UVC 1.5 section 2.4.3.3). */
ULONG rdcu_cam_image_bytes(ULONG packet)
{
    return packet > 2 ? packet - 2 : 0;
}

/* The core's StartNow: the packet bound and first packet count from the layer
   below's largest transfer (max_transfer, 0 for none), then IsoTransfers with
   this host's queue and transfer limit. The time queued, saturated, and held
   to the packets a pipe is granted (most_packets, 0 for no such bound); 0
   where one packet is above the largest transfer. */
static ULONG cam_plan_queue(ULONG speed, ULONG packet, ULONG service, ULONG max_transfer,
                            ULONG most_packets, ULONG *packets, ULONG *transfers)
{
    ULONG max_packets = RDCUVD_PKT_MAX, intervals;
    if (max_transfer && max_transfer / packet < max_packets)
        max_packets = max_transfer / packet;
    *packets = speed >= RDCU_SPEED_HIGH ? CAM_CORE_PACKETS_HS : CAM_CORE_PACKETS_FS;
    if (max_transfer && *packets * packet > max_transfer)
        *packets = max_transfer / packet;
    if (!*packets) return 0;
    *transfers = rdcu_cam_iso_transfers(cam_ask_ms, RDCU_CAM_XFER_MAX, service,
                                        max_packets, packets);
    intervals = *transfers * *packets;
    if (most_packets && intervals > most_packets) intervals = most_packets;
    return service > 0xFFFFFFFFUL / intervals ? 0xFFFFFFFFUL : intervals * service;
}

/* bInterval in microframes, a reserved one clamped as the cores do
   (usbxfer.c, UsbIsoSlotUframes). */
static ULONG cam_uframes(ULONG speed, ULONG ep_interval)
{
    return (speed >= RDCU_SPEED_HIGH ? 1UL : 8UL) << cam_interval(ep_interval > 16 ? 16 : ep_interval);
}

/* The packets EHCI's and xHCI's cores grant a pipe: the setting's time and one
   frame at 125 us, bounded (rdc-usb-core's record 0063, sections 15 and 16).
   0 for a pipe with another queue, as xHCI's without the setting: a start
   asks that one. */
static ULONG cam_grant(unsigned hc, ULONG speed, ULONG ep_interval, ULONG queue_ms)
{
    ULONG interval = cam_uframes(speed, ep_interval), packets;
    ULONG most = hc == RDCU_CAM_HC_EHCI ? RDCU_CAM_EHCI_MOST : RDCU_CAM_XHCI_MOST;
    if (hc < RDCU_CAM_HC_EHCI || (hc == RDCU_CAM_HC_EHCI && speed < RDCU_SPEED_HIGH) ||
        (hc == RDCU_CAM_HC_XHCI && !queue_ms)) return 0;
    if (queue_ms >= most * interval / 8) packets = most;
    else packets = (queue_ms * 8 + interval - 1) / interval + 8;
    if (packets > most) packets = most;
    if (hc == RDCU_CAM_HC_EHCI && packets < RDCU_CAM_EHCI_USUAL) packets = RDCU_CAM_EHCI_USUAL;
    return packets;
}

/* USB 2.0 table 9-13 and UVC 1.5 section 3.7.2. A mode listing
   estimates the payload from the advertised frame and interval. Start
   rechecks after the probe, with the alternate and buffers it acquired. */
RDCUCL_STATUS rdcu_cam_plan_preview(const RDCU_DEV_INFO *di, unsigned vs,
                                    const WINUSB_VID_START *in,
                                    const WINUSB_VID_FORMAT *format,
                                    const WINUSB_VID_FRAME *frame,
                                    ULONG max_transfer, unsigned hc, ULONG queue_ms,
                                    RDCUVD_PLAN *p)
{
    unsigned iface = 256, alt = 0;
    unsigned bulk = 0;
    unsigned endpoint, alternates = 0;
    ULONG sizes[CAM_CORE_ALTS];
    int exact, carried = 0, queues = 0;
    ULONG service = 0, frame_time, bytes, stream, packets, transfers, ep_interval = 0, pixels;
    const UCHAR *d, *end;

    if (!di->Config) return RDCUCL_E_GONE;
    p->PacketBytes = p->Packets = 0;
    /* The core's frame buffer (StartNow), with the descriptor's size for the
       probe's: at least an uncompressed frame's exact size, and a JPEG frame
       held to about a byte a pixel. */
    bytes = frame->MaxFrameSize;
    pixels = (ULONG)frame->Width * frame->Height;
    if (format->FourCC == WINUSB_FCC_MJPG) {
        if (bytes > pixels + 65536UL) bytes = pixels + 65536UL;
        if (bytes < pixels / 4 + 65536UL) bytes = pixels / 4 + 65536UL;
    } else if (format->FourCC == WINUSB_FCC_YUY2 || format->FourCC == WINUSB_FCC_NV12) {
        if (pixels > 0x1000000UL) return RDCUCL_E_NOMEM;
        pixels += format->FourCC == WINUSB_FCC_YUY2 ? pixels : (pixels + 1) / 2;
        if (bytes < pixels) bytes = pixels;
    }
    /* What each frame streams: an uncompressed one its exact size, however
       large a buffer the camera asks; of any other only the bound is known. */
    exact = format->FourCC == WINUSB_FCC_YUY2 || format->FourCC == WINUSB_FCC_NV12;
    stream = exact ? pixels : bytes;
    if (!bytes || bytes > 0x1000000UL) return RDCUCL_E_NOMEM;
    frame_time = in->Interval ? in->Interval : 10000UL;
    end = di->Config + di->ConfigLength;
    endpoint = cam_stream_endpoint(di->Config, end, vs);
    if (!(endpoint & 0x80) || endpoint & 0x70 || !(endpoint & 0x0F)) return RDCUCL_E_NOT_SUPPLIED;
    for (d = di->Config; end - d >= 2 && d[0] >= 2 && d[0] <= end - d; d += d[0]) {
        if (d[1] == 4 && d[0] >= 9) {
            iface = d[2];
            alt = d[3];
        } else if (iface == vs && d[1] == 5 && d[0] >= 7 &&
                   d[2] == endpoint) {
            unsigned type = d[3] & 3;
            if (type == 2 && !alt && !(d[5] & 0xE0)) bulk = 1;
            if (type == 1 && alt) {
                ULONG us = (di->Speed >= RDCU_SPEED_HIGH ? 125UL : 1000UL) << cam_interval(d[6]);
                ULONG packet = cam_packet_bytes(di->Speed, d, end);
                /* Prefer the smallest advertised interval payload that carries the
                   frame in the frame's time (in 100 ns units). Where none does,
                   leave the fastest for the probe to try. A compressed frame's
                   size is a bound that the probe's payload may stay well under, so
                   for it an alternate whose queue passes admission goes before
                   one whose queue does not; for an uncompressed frame, one that
                   also carries it. The core keeps CAM_CORE_ALTS, and
                   of those of one size takes the first. */
                if (packet && alternates < CAM_CORE_ALTS) {
                    unsigned i = 0;
                    int carries = !rdcu_cam_product_above(stream, us * 10, rdcu_cam_image_bytes(packet), frame_time);
                    int queue = (carries || !exact) &&
                                cam_plan_queue(di->Speed, packet, us, max_transfer,
                                               cam_grant(hc, di->Speed, d[6], queue_ms),
                                               &packets, &transfers) >
                                CAM_EST_NEED_US;
                    while (i < alternates && sizes[i] != packet) ++i;
                    sizes[alternates++] = packet;
                    if (i + 1 < alternates) continue;
                    if (!p->PacketBytes || (queue && !queues) || (queue == queues &&
                        ((carries && packet < p->PacketBytes) ||
                         (!carried && rdcu_cam_product_above(packet, service, p->PacketBytes, us))))) {
                        p->PacketBytes = packet;
                        ep_interval = d[6];
                        service = us;
                        carried = carries;
                        queues = queue;
                    }
                }
            }
        }
    }
    p->FourCC = format->FourCC;
    /* What the listing's rate check reads (rdcucamg.c); the camera's own
       payload is known only after the probe. */
    p->Width = frame->Width;
    p->Height = frame->Height;
    p->Interval = in->Interval;
    p->EpInterval = ep_interval;
    p->Payload = 0;
    p->FrameBytes = bytes;
    p->FrameAlloc = bytes + 4096;
    p->Frames = 3;
    p->Speed = di->Speed;
    p->Iso = p->PacketBytes != 0;
    if (!p->Iso) {
        if (!bulk) return RDCUCL_E_NOT_SUPPLIED;
        p->Transfers = CAM_CORE_XFERS;
        p->TransferBytes = CAM_BULK_LEAST;
        return RDCUCL_OK;
    }
    p->QueuedUs = cam_plan_queue(di->Speed, p->PacketBytes, service, max_transfer,
                                 cam_grant(hc, di->Speed, ep_interval, queue_ms), &packets, &transfers);
    /* The core would ask for one packet longer than the largest transfer,
       which the adapter refuses at pipe open. */
    p->Packets = packets;
    if (!packets) return RDCUCL_E_NOBW;
    p->Transfers = transfers;
    p->TransferBytes = p->Packets * p->PacketBytes;
    return RDCUCL_OK;
}

/* A controller core's own blocks for the pipe, at block; how many. */
static unsigned cam_core_blocks(const RDCUVD_PLAN *p, unsigned hc, ULONG queue_ms,
                                struct rdcu_cam_block *block)
{
    ULONG interval = cam_uframes(p->Speed, p->EpInterval);
    ULONG packets = cam_grant(hc, p->Speed, p->EpInterval, queue_ms);
    block[0].kind = RDCU_CAM_HEAP;
    block[0].bytes = RDCU_CAM_PIPE_HEAP;
    if (!p->Iso || (!packets && hc != RDCU_CAM_HC_XHCI)) return 1;
    if (hc == RDCU_CAM_HC_EHCI) {
        block[0].kind = RDCU_CAM_RING;
        block[0].bytes = RDCU_CAM_EHCI_USUAL;
        block[0].align = block[0].boundary = 0;
        if (packets > RDCU_CAM_EHCI_USUAL) {
            block[0].bytes = packets;
            block[0].align = RDCU_CAM_EHCI_RESERVE;
            /* Without the reserve the core gives the usual ring, which will do
               where that alone passes admission. */
            if (RDCU_CAM_EHCI_USUAL * 125 * interval > CAM_EST_NEED_US)
                block[0].boundary = RDCU_CAM_EHCI_USUAL;
        }
        return 1;
    }
    block[0].bytes = RDCU_CAM_XHCI_HEAP;
    block[1].kind = RDCU_CAM_DMA;
    /* Two TRBs of 16 bytes a packet and three more, doubled by the ring pad;
       without the setting, the core's own ring at its longest. */
    block[1].bytes = packets ? ((2 * packets + 3) * 32 + 4095) & ~4095UL : RDCU_CAM_XHCI_OWN;
    /* For the raised grant, whose ring the pad cannot double in 64 KB. */
    if (block[1].bytes > RDCU_CAM_XHCI_RING) block[1].bytes = RDCU_CAM_XHCI_RING;
    /* A longer ring is no more than wished for where 512 packets will do. */
    if (block[1].bytes > RDCU_CAM_XHCI_LEAST &&
        RDCU_CAM_XHCI_LESS * 125 * interval > CAM_EST_NEED_US)
        block[1].bytes = RDCU_CAM_XHCI_LEAST;
    block[1].align = 4096;
    block[1].boundary = 65536UL;
    return 2;
}

RDCUCL_STATUS rdcu_cam_plan_budget(const struct rdcu_cam_plan_ops *ops,
                                   const struct rdcu_cam_plan_scratch *scratch,
                                   const RDCUVD_PLAN *p, int negotiated,
                                   unsigned hc, ULONG queue_ms, struct rdcu_cam_budget *b)
{
    struct rdcu_cam_block *blocks = scratch->blocks;
    ULONG slots, boundary, pipe, table, i;
    unsigned n = 0;
    int late;
    struct rdcu_cam_block ring[2];
    RDCU_ISO_INFO iso;
    RDCUCL_STATUS rc;
    b->lead_us = CAM_EST_LEAD_US;
    b->submit_us = CAM_EST_SUBMIT_US;
    if (negotiated) {
        rc = ops->stream_info(p->Pipe, p->Iso ? &iso : NULL, &slots);
        if (rc != RDCUCL_OK) return rc == RDCUCL_E_NOT_SUPPLIED ? RDCUCL_E_NOBW : rc;
        /* The accepted pipe and the allocated buffers account for all
           reservations, including the controller's descriptors. */
        if (p->Iso) {
            ULONG intervals = p->Transfers * p->Packets;
            if (!intervals || !iso.IntervalUframes || iso.Lead > 0xFFFFFFFFUL / 1000 ||
                (iso.MaxPacketBytes && p->PacketBytes > iso.MaxPacketBytes))
                return RDCUCL_E_NOBW;
            b->lead_us = iso.Lead * 1000;
            b->max_packets = iso.MaxPackets;
            /* EHCI gives the usual queue where the deep ring would not leave
               the reserve: the pool is short, not the controller. xHCI has
               more reasons for a short grant, and the glue goes by the
               estimate before the start (rdcucamg.c). */
            if (hc == RDCU_CAM_HC_EHCI) {
                (void)cam_core_blocks(p, hc, queue_ms, ring);
                b->pool_short = ring[0].kind == RDCU_CAM_RING && ring[0].align &&
                                iso.MaxPackets <= RDCU_CAM_EHCI_USUAL;
            }
            if (iso.MaxPackets < intervals) intervals = iso.MaxPackets;
            b->queued_us = 0;
            if (intervals)
                b->queued_us = iso.IntervalUframes > 0xFFFFFFFFUL / 125 / intervals ?
                               0xFFFFFFFFUL : iso.IntervalUframes * 125 * intervals;
        }
        b->reserved_transfers = slots;
        return RDCUCL_OK;
    }
    b->heap = scratch->heap;
    b->pages = scratch->pages;
    b->heap_count = ops->pool_runs(0, scratch->heap, scratch->heap_capacity, cam_run);
    b->page_count = ops->pool_runs(1, scratch->pages, scratch->page_capacity, cam_run);
    b->page_capacity = scratch->page_capacity;
    b->entries = ops->pool_entries();
    ops->stream_bytes(p->TransferBytes, p->Transfers, p->Packets, 1,
                      &pipe, &table, &boundary);
    /* The core reserves an isochronous endpoint, its pipe, when it selects the
       alternate; the adapter allocates after that, then opens the pipe, a
       bulk one's first. xHCI made a bulk one at the configuration, before
       this pool was looked at. */
    late = !p->Iso;
    if (!late) n = cam_core_blocks(p, hc, queue_ms, blocks);
    blocks[n].kind = RDCU_CAM_HEAP;
    blocks[n++].bytes = pipe;
    blocks[n].kind = RDCU_CAM_HEAP;
    blocks[n++].bytes = table;
    for (i = 0; i < p->Transfers; ++i) {
        struct rdcu_cam_block *block = &blocks[n++];
        block->kind = RDCU_CAM_DMA;
        block->bytes = p->TransferBytes;
        block->align = 4096;
        block->boundary = boundary;
    }
    if (hc != RDCU_CAM_HC_XHCI) {
        /* The pipe's spare request, then one for each transfer submitted. */
        blocks[n].kind = RDCU_CAM_HEAP;
        blocks[n++].bytes = RDCU_CAM_REQUEST;
        b->request_bytes = RDCU_CAM_REQUEST;
        b->list_bytes = p->Iso ? p->Packets * RDCU_CAM_REQUEST_PACKET : 0;
        if (late) n += cam_core_blocks(p, hc, queue_ms, &blocks[n]);
    } else {
        b->request_bytes = RDCU_CAM_XHCI_NODE;
        b->list_bytes = 0;
    }
    b->extra = blocks;
    b->extra_count = n;
    if (p->Transfers > CAM_CORE_XFERS || p->Packets > CAM_CORE_PACKETS_HS) {
        /* Round up the core's dynamic descriptor and packet array estimate. */
        blocks[b->extra_count].kind = RDCU_CAM_CLASS;
        blocks[b->extra_count++].bytes =
            p->Transfers * (128UL + p->Packets * sizeof(RDCUCL_ISO_PACKET));
    }
    return RDCUCL_OK;
}
