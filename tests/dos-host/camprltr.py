#!/usr/bin/env python3
"""Build and run altered copies of the camera planner. Each must fail a check."""
import argparse
import os
import subprocess
import sys
sys.path.insert(0, os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")))
import altpar  # noqa: E402

ALTERATIONS = [
    ("skip the control interface header", "vc + vc[0]", "vc + vc[0] + 13"),
    ("scan past the next interface", "if (d[1] == 4) break;", "if (d[1] == 2) break;"),
    ("accept another class descriptor type", "if (d[1] == 0x24", "if (d[1] == 0x25"),
    ("require an oversized header", "d[0] >= 13 && d[2] == 1 && d[11]", "d[0] > 13 && d[2] == 1 && d[11]"),
    ("accept a short header", "d[0] >= 13 && d[2] == 1 && d[11]", "d[0] >= 12 && d[2] == 1 && d[11]"),
    ("take the endpoint of another class descriptor", "inside && d[1] == 0x24", "inside && d[1] == 0x25"),
    ("take the endpoint of another header subtype", "d[2] == 1) return d[6];", "d[2] == 2) return d[6];"),
    ("want a longer input header", "d[0] >= 13 && d[2] == 1) return", "d[0] > 13 && d[2] == 1) return"),
    ("accept another header subtype", "d[2] == 1 && d[11]", "d[2] == 2 && d[11]"),
    ("count an empty header", "&& d[11])", ")"),
    ("read the wrong claimed interface", "vs = d[12];", "vs = d[11];"),
    ("claim an alternate interface", "&& !d[3] &&", "&& d[3] &&"),
    ("ignore the interface class", " && d[5] == 0x0E", ""),
    ("ignore the interface subclass", " && d[6] == 2", ""),
    ("ignore a named interface", "(vs == 256 || d[2] == vs)", "1"),
    ("require a named interface", "vs == 256 || d[2] == vs", "d[2] == vs"),
    ("return a valid interface on a miss", "return 256;", "return 255;"),
    ("accept a truncated descriptor in the claim scan",
     "d[0] <= end - d; d += d[0])\r\n        if", "d[0] <= end - d + 1; d += d[0])\r\n        if"),
    ("misreport a missing configuration", "return RDCUCL_E_GONE;", "return RDCUCL_E_NOT_SUPPLIED;"),
    ("accept a zero frame", "!bytes || bytes > 0x1000000UL", "bytes > 0x1000000UL"),
    ("refuse the largest frame", "bytes > 0x1000000UL", "bytes >= 0x1000000UL"),
    ("accept an oversized frame", "bytes > 0x1000000UL", "bytes > 0x1000001UL"),
    ("require a longer interface descriptor", "if (d[1] == 4 && d[0] >= 9) {",
     "if (d[1] == 4 && d[0] > 9) {"),
    ("accept a different interface's endpoint", "iface == vs && d[1] == 5", "d[1] == 5"),
    ("accept a short interface descriptor", "if (d[1] == 4 && d[0] >= 9) {",
     "if (d[1] == 4 && d[0] >= 8) {"),
    ("accept a short endpoint descriptor", "d[1] == 5 && d[0] >= 7",
     "d[1] == 5 && d[0] >= 6"),
    ("require a longer endpoint descriptor", "d[1] == 5 && d[0] >= 7", "d[1] == 5 && d[0] > 7"),
    ("decode the wrong packet high byte", "(ULONG)d[5] << 8", "(ULONG)d[5] << 7"),
    ("include endpoint attribute flags in the type", "unsigned type = d[3] & 3;", "unsigned type = d[3];"),
    ("accept bulk on any alternate", "type == 2 && !alt", "type == 2"),
    ("accept a zero payload as one byte", "                if (packet && alt","                if (!packet) packet = 1;\r\n                if (packet && alt"),
    ("treat high speed as full speed", ">= RDCU_SPEED_HIGH ? 125UL", "> RDCU_SPEED_HIGH ? 125UL"),
    ("use the wrong full-speed frame time", "? 125UL : 1000UL", "? 125UL : 999UL"),
    ("use the wrong microframe time", "? 125UL : 1000UL", "? 124UL : 1000UL"),
    ("accept a short companion", "d[d[0]] >= 6", "d[d[0]] >= 5"),
    ("accept another companion type", "d[d[0] + 1] == 0x30", "d[d[0] + 1] != 0x30"),
    ("decode the wrong companion high byte", "(ULONG)d[d[0] + 5] << 8", "(ULONG)d[d[0] + 5] << 7"),
    ("replace a carrying packet with a faster one", "(!carried && rdcu", "(rdcu"),
    ("replace an equal-rate fallback", "rdcu_cam_product_above(packet, service, p->PacketBytes, us)",
     "!rdcu_cam_product_above(p->PacketBytes, us, packet, service)"),
    ("refuse a packet whose rate just fits", "!rdcu_cam_product_above(stream, us * 10, rdcu_cam_image_bytes(packet), frame_time)",
     "rdcu_cam_product_above(rdcu_cam_image_bytes(packet), frame_time, stream, us * 10)"),
    ("round the frame's time to milliseconds", "in->Interval ? in->Interval : 10000UL",
     "in->Interval >= 10000UL ? in->Interval / 10000UL * 10000UL : 10000UL"),
    ("take no frame time as none", "in->Interval ? in->Interval : 10000UL", "in->Interval"),
    ("prefer larger fitting packets", "carries && packet < p->PacketBytes", "carries && packet > p->PacketBytes"),
    ("forget that the packet carries the frame", "carried = carries;", "carried = 0;"),
    ("compare the low words only", "return hi[0] > hi[1] || (hi[0] == hi[1] && lo[0] > lo[1]);",
     "return lo[0] > lo[1];"),
    ("take any IN endpoint of the interface", "d[2] == endpoint)", "(d[2] & 0x80))"),
    ("take another interface's input header", "inside = d[2] == vs && !d[3];", "inside = !d[3];"),
    ("accept an endpoint 0", " || !(endpoint & 0x0F)", ""),
    ("accept an OUT endpoint", "!(endpoint & 0x80) || ", ""),
    ("accept an endpoint with reserved address bits", " || endpoint & 0x70", ""),
    ("accept reserved size bits", "size & 0xE000UL || ", ""),
    ("accept the reserved multiplier", " || more == 3) return 0;", ") return 0;"),
    ("accept a multiplier at full speed", "    if (speed == RDCU_SPEED_FULL && more) return 0;\r\n", ""),
    ("accept 512 bytes twice a microframe", "size < 513", "size < 512"),
    ("refuse 513 bytes twice a microframe", "size < 513", "size < 514"),
    ("accept 682 bytes three times a microframe", "size < 683", "size < 682"),
    ("refuse 683 bytes three times a microframe", "size < 683", "size < 684"),
    ("take an empty packet", "    if (!size) return 0;\r\n", "    if (!size) return 1;\r\n"),
    ("include a multiplier bit in the payload", "size &= 0x7FFUL;", "size &= 0xFFFUL;"),
    ("decode the wrong multiplier bits", "more = size >> 11 & 3;", "more = size >> 12 & 3;"),
    ("omit the first transaction", "return size * (1 + more);", "return size * more;"),
    ("accept a companion at high speed", "if (speed >= RDCU_SPEED_SUPER)", "if (speed >= RDCU_SPEED_HIGH)"),
    ("refuse a companion at super speed", "if (speed >= RDCU_SPEED_SUPER)", "if (speed > RDCU_SPEED_SUPER)"),
    ("accept a truncated companion", "end - d >= d[0] + d[d[0]] && ", ""),
    ("ignore the burst", "(d[d[0] + 2] + 1UL) * ", ""),
    ("ignore the companion's multiplier", " * ((d[d[0] + 3] & 3) + 1UL)", ""),
    ("take a companion's reserved bits as its multiplier", "(d[d[0] + 3] & 3)", "d[d[0] + 3]"),
    ("accept a bulk endpoint with reserved size bits", " && !(d[5] & 0xE0)) bulk", ") bulk"),
    ("stream the whole buffer of an uncompressed frame",
     "stream = exact ? pixels : bytes;", "stream = bytes;"),
    ("accept isochronous on alternate zero", "if (type == 1 && alt) {", "if (type == 1) {"),
    ("reject interval one", "interval >= 1 && interval <= 16 ?", "interval > 1 && interval <= 16 ? 1 +"),
    ("take interval sixteen as reserved", "interval <= 16", "interval < 16"),
    ("shift by interval seventeen", "interval <= 16", "interval <= 17"),
    ("shift by interval zero", "interval >= 1 && interval <= 16 ? (unsigned)interval - 1 : 0",
     "interval <= 16 ? (unsigned)interval - 1 : 0"),
    ("double the service interval", "(unsigned)interval - 1", "(unsigned)interval"),
    ("ignore the endpoint's interval for the ring", "<< cam_interval(ep_interval > 16 ? 16 : ep_interval)", "<< 0"),
    ("ask no page left free on EHCI", "block[0].align = RDCU_CAM_EHCI_RESERVE;", "block[0].align = 0;"),
    ("give the usual ring where it is too short", "if (RDCU_CAM_EHCI_USUAL * 125 * interval > CAM_EST_NEED_US)", "if (1)"),
    ("ask xHCI's longest ring where a short one will do", "block[1].bytes = RDCU_CAM_XHCI_LEAST;", ";"),
    ("ask xHCI's short ring where it is too short", "RDCU_CAM_XHCI_LESS * 125 * interval > CAM_EST_NEED_US)", "1)"),
    ("call a short pool the controller's grant", "iso.MaxPackets <= RDCU_CAM_EHCI_USUAL;", "0;"),
    ("call any short grant the pool's", "ring[0].kind == RDCU_CAM_RING && ring[0].align &&", ""),
    ("queue past the controller's grant", "    if (most_packets && intervals > most_packets) intervals = most_packets;\r\n", ""),
    ("choose an alternate past the controller's grant", "cam_grant(hc, di->Speed, d[6], queue_ms),", "0,"),
    ("give UHCI and OHCI the deep queue's grant", "if (hc < RDCU_CAM_HC_EHCI || (hc", "if ((hc"),
    ("forget EHCI's usual queue", "    if (hc == RDCU_CAM_HC_EHCI && packets < RDCU_CAM_EHCI_USUAL) packets = RDCU_CAM_EHCI_USUAL;\r\n", ""),
    ("grant xHCI less than the core does", ": RDCU_CAM_XHCI_MOST;", ": RDCU_CAM_XHCI_LESS;"),
    ("count the payload's header as image", "return packet > 2 ? packet - 2 : 0;", "return packet;"),
    ("never give the usual ring", "block[0].boundary = RDCU_CAM_EHCI_USUAL;", "block[0].boundary = 0;"),
    ("take every alternate", "if (packet && alternates < CAM_CORE_ALTS)", "if (packet && alternates < CAM_CORE_ALTS + 1)"),
    ("keep one alternate fewer", "if (packet && alternates < CAM_CORE_ALTS)", "if (packet && alternates + 1 < CAM_CORE_ALTS)"),
    ("count an alternate with no payload", "if (packet && alternates < CAM_CORE_ALTS)",
     "if (!packet) ++alternates;\r\n                if (packet && alternates < CAM_CORE_ALTS)"),
    ("take the second alternate of a size", "if (i + 1 < alternates) continue;", ""),
    ("use larger bulk transfers", "p->TransferBytes = CAM_BULK_LEAST;", "p->TransferBytes = 0x8000;"),
    ("charge the pipe to pages", "blocks[n].kind = RDCU_CAM_HEAP;\r\n    blocks[n++].bytes = pipe;",
     "blocks[n].kind = RDCU_CAM_DMA;\r\n    blocks[n++].bytes = pipe;"),
    ("charge the table to pages", "blocks[n].kind = RDCU_CAM_HEAP;\r\n    blocks[n++].bytes = table;",
     "blocks[n].kind = RDCU_CAM_DMA;\r\n    blocks[n++].bytes = table;"),
    ("leave the spare request out", "        blocks[n].kind = RDCU_CAM_HEAP;\r\n        blocks[n++].bytes = RDCU_CAM_REQUEST;\r\n", ""),
    ("leave the later requests out", "b->request_bytes = RDCU_CAM_REQUEST;", "b->request_bytes = 0;"),
    ("leave the packet lists out", "p->Packets * RDCU_CAM_REQUEST_PACKET", "0"),
    ("count one block too many", "b->extra_count = n;", "b->extra_count = n + 1;"),
    ("bound a queue without the setting", " ||\r\n        (hc == RDCU_CAM_HC_XHCI && !queue_ms)) return 0;", ") return 0;"),
    ("give a split pipe the deep queue", " || (hc == RDCU_CAM_HC_EHCI && speed < RDCU_SPEED_HIGH) ||", " ||"),
    ("take xHCI's own ring for one of no packet", "packets ? ((2 * packets + 3) * 32 + 4095) & ~4095UL : RDCU_CAM_XHCI_OWN",
     "((2 * packets + 3) * 32 + 4095) & ~4095UL"),
    ("give a bulk pipe the deep queue", "if (!p->Iso || (!packets", "if ((!packets"),
    ("count a full-speed interval in microframes", "? 1UL : 8UL) <<", "? 1UL : 1UL) <<"),
    ("grant no more than the setting's own time", "- 1) / interval + 8;", "- 1) / interval;"),
    ("round the granted packets down", "(queue_ms * 8 + interval - 1) / interval", "queue_ms * 8 / interval"),
    ("grant past the core's most", "if (packets > most) packets = most;", ""),
    ("size the xHCI ring without its pad", "(2 * packets + 3) * 32", "(2 * packets + 3) * 16"),
    ("prefer a queue that fits whatever the rate", "int queue = (carries || !exact) &&", "int queue ="),
    ("ask a compressed frame's bound of the alternate", "(carries || !exact) &&", "carries &&"),
    ("ignore the queue of an uncompressed frame", "(carries || !exact) &&", "!exact &&"),
    ("open a bulk pipe before the adapter's blocks", "late = !p->Iso;", "late = 0;"),
    ("open an isochronous pipe after the adapter's blocks", "late = !p->Iso;", "late = 1;"),
    ("charge xHCI the cores' requests", "if (hc != RDCU_CAM_HC_XHCI) {", "if (1) {"),
    ("leave xHCI's nodes out", "b->request_bytes = RDCU_CAM_XHCI_NODE;", "b->request_bytes = 0;"),
    ("size a ring by the video core's reserved interval", "ep_interval > 16 ? 16 : ep_interval", "ep_interval"),
    ("forget that the queue fits", "queues = queue;", "queues = 0;"),
    ("take the xHCI ring in single pages", "    block[1].kind = RDCU_CAM_DMA;\r\n", ""),
    ("let the xHCI ring cross its window", "block[1].boundary = 65536UL;", "block[1].boundary = 0;"),
    ("take a JPEG frame's advertised size whole", "bytes > pixels + 65536UL) bytes", "0) bytes"),
    ("hold a JPEG frame to its pixels", "bytes > pixels + 65536UL) bytes = pixels + 65536UL;",
     "bytes > pixels) bytes = pixels;"),
    ("take a small JPEG frame size as it is", "if (bytes < pixels / 4 + 65536UL) bytes", "if (0) bytes"),
    ("take a small uncompressed frame size as it is", "if (bytes < pixels) bytes = pixels;", ""),
    ("size YUY2 as NV12", "format->FourCC == WINUSB_FCC_YUY2 ? pixels : (pixels + 1) / 2",
     "(pixels + 1) / 2"),
    ("size NV12 as YUY2", "format->FourCC == WINUSB_FCC_YUY2 ? pixels : (pixels + 1) / 2", "pixels"),
    ("drop NV12's odd byte", "(pixels + 1) / 2", "pixels / 2"),
    ("let a huge frame's size wrap", "if (pixels > 0x1000000UL) return RDCUCL_E_NOMEM;", ""),
    ("allocate no frame padding", "p->FrameAlloc = bytes + 4096;", "p->FrameAlloc = bytes;"),
    ("use fewer bulk transfers", "p->Transfers = CAM_CORE_XFERS;", "p->Transfers = 5;"),
    ("allocate fewer frames", "p->Frames = 3;", "p->Frames = 2;"),
    ("use fewer high-speed packets", "? CAM_CORE_PACKETS_HS : CAM_CORE_PACKETS_FS",
     "? CAM_CORE_PACKETS_FS : CAM_CORE_PACKETS_FS"),
    ("use more full-speed packets", "? CAM_CORE_PACKETS_HS : CAM_CORE_PACKETS_FS",
     "? CAM_CORE_PACKETS_HS : CAM_CORE_PACKETS_HS"),
    ("do not clamp the initial packet count", "*packets = max_transfer / packet;",
     "*packets = 1;"),
    ("bound the packets without the largest transfer",
     "if (max_transfer && max_transfer / packet < max_packets)", "if (0)"),
    ("take no largest transfer as a zero one", "if (max_transfer && *packets * packet > max_transfer)",
     "if (*packets * packet > max_transfer)"),
    ("plan a longer queue than the host asks", "rdcu_cam_iso_transfers(RDCU_CAM_QUEUE_MS,",
     "rdcu_cam_iso_transfers(RDCU_CAM_QUEUE_MS + 1,"),
    ("plan with the core's default transfer limit", "RDCU_CAM_XFER_MAX, service,", "0, service,"),
    ("take the ceiling for a zero limit", "if (xfer_max == 0) return RDCUVD_XFER_MAX;",
     "if (xfer_max == 0) return RDCUVD_XFER_CEIL;"),
    ("ignore the transfer ceiling", "return xfer_max > RDCUVD_XFER_CEIL ? RDCUVD_XFER_CEIL : xfer_max;",
     "return xfer_max;"),
    ("start at six below a lower limit", "ULONG minimum = limit < CAM_CORE_XFERS ? limit : CAM_CORE_XFERS;",
     "ULONG minimum = CAM_CORE_XFERS;"),
    ("take the limit for no queue", "if (queue_ms == 0) return minimum;", "if (queue_ms == 0) return limit;"),
    ("count from one transfer", "for (count = minimum;", "for (count = 1;"),
    ("stop one short of the limit", "count <= limit; count++", "count < limit; count++"),
    ("drop the remainder milliseconds", " + (span % 1000) * count / 1000", ""),
    ("refuse a queue that just reaches", "if (queue_ms <= (span / 1000)", "if (queue_ms < (span / 1000)"),
    ("double past the packet bound", "if (*packets > max_packets / 2) return limit;",
     "if (*packets > max_packets) return limit;"),
    ("triple the packets", "*packets *= 2;", "*packets *= 3;"),
    ("misreport a zero packet budget", "if (!packets) return RDCUCL_E_NOBW;",
     "if (!packets) return RDCUCL_E_NOMEM;"),
    ("saturate the preview below the 32-bit limit", "service > 0xFFFFFFFFUL / intervals",
     "service > 0x7FFFFFFFUL / intervals"),
    ("multiply by transfers for the transfer size", "p->TransferBytes = p->Packets * p->PacketBytes;",
     "p->TransferBytes = p->Transfers * p->PacketBytes;"),
    ("leave the endpoint interval out", "                        ep_interval = d[6];\r\n", ""),
    ("give the plan no frame interval", "p->Interval = in->Interval;", "p->Interval = 0;"),
    ("leave the width out", "    p->Width = frame->Width;\r\n", ""),
    ("leave the height out", "    p->Height = frame->Height;\r\n", ""),
    ("leave the payload as it was", "    p->Payload = 0;\r\n", ""),
    ("reduce the estimated lead", "#define CAM_EST_LEAD_US 4000UL", "#define CAM_EST_LEAD_US 3999UL"),
    ("reduce the estimated submit time", "#define CAM_EST_SUBMIT_US 1000UL", "#define CAM_EST_SUBMIT_US 999UL"),
    ("request iso limits for bulk", "p->Iso ? &iso : NULL", "&iso"),
    ("pass through a stream info refusal", "rc == RDCUCL_E_NOT_SUPPLIED ? RDCUCL_E_NOBW : rc", "rc"),
    ("misreport other stream info refusals", "? RDCUCL_E_NOBW : rc", "? RDCUCL_E_NOBW : RDCUCL_E_BUSY"),
    ("count an empty negotiated queue as one interval",
     "ULONG intervals = p->Transfers * p->Packets;\r\n            if (!intervals",
     "ULONG intervals = (p->Transfers ? p->Transfers : 1) * p->Packets;\r\n            if (!intervals"),
    ("reject a one-microframe interval", "!iso.IntervalUframes", "iso.IntervalUframes <= 1"),
    ("accept a zero-microframe interval", "!iso.IntervalUframes || ", ""),
    ("refuse the largest representable lead", "iso.Lead > 0xFFFFFFFFUL / 1000", "iso.Lead >= 0xFFFFFFFFUL / 1000"),
    ("permit lead conversion overflow", "iso.Lead > 0xFFFFFFFFUL / 1000", "iso.Lead > 0xFFFFFFFFUL / 999"),
    ("scale lead by the wrong factor", "b->lead_us = iso.Lead * 1000;", "b->lead_us = iso.Lead * 125;"),
    ("ignore the controller grant", "if (iso.MaxPackets < intervals) intervals = iso.MaxPackets;", ""),
    ("ignore the buffered packet count", "if (iso.MaxPackets < intervals) intervals = iso.MaxPackets;",
     "intervals = iso.MaxPackets;"),
    ("treat zero byte limit as a prohibition", "iso.MaxPacketBytes && ", ""),
    ("reject a packet of exactly the byte limit", "p->PacketBytes > iso.MaxPacketBytes",
     "p->PacketBytes >= iso.MaxPacketBytes"),
    ("permit an oversized packet", "p->PacketBytes > iso.MaxPacketBytes", "p->PacketBytes > iso.MaxPacketBytes + 1"),
    ("saturate the negotiated queue too soon", "iso.IntervalUframes > 0xFFFFFFFFUL / 125 / intervals",
     "iso.IntervalUframes >= 0xFFFFFFFFUL / 125 / intervals"),
    ("allow a negotiated queue to wrap", "iso.IntervalUframes > 0xFFFFFFFFUL / 125 / intervals",
     "iso.IntervalUframes > 0xFFFFFFFFUL / 125 / intervals + 1"),
    ("convert negotiated microframes to milliseconds", "iso.IntervalUframes * 125 * intervals",
     "iso.IntervalUframes * 1000 * intervals"),
    ("use the requested count for the reserved count", "b->reserved_transfers = slots;",
     "b->reserved_transfers = p->Transfers;"),
    ("collect page runs ahead of heap runs",
     "    b->heap_count = ops->pool_runs(0, scratch->heap, scratch->heap_capacity, cam_run);\r\n"
     "    b->page_count = ops->pool_runs(1, scratch->pages, scratch->page_capacity, cam_run);",
     "    b->page_count = ops->pool_runs(1, scratch->pages, scratch->page_capacity, cam_run);\r\n"
     "    b->heap_count = ops->pool_runs(0, scratch->heap, scratch->heap_capacity, cam_run);"),
    ("use page runs for the heap", "ops->pool_runs(0,", "ops->pool_runs(1,"),
    ("use heap runs for pages", "b->page_count = ops->pool_runs(1,", "b->page_count = ops->pool_runs(0,"),
    ("use heap capacity for the page allocator", "b->page_count = ops->pool_runs(1, scratch->pages, scratch->page_capacity, cam_run", "b->page_count = ops->pool_runs(1, scratch->pages, scratch->heap_capacity, cam_run"),
    ("store the wrong number of page runs", "b->page_count = ops->pool_runs", "b->heap_count = ops->pool_runs"),
    ("lose pool entries", "b->entries = ops->pool_entries();", "b->entries = ops->pool_entries() - 1;"),
    ("trade the run address and size", "run->base = base;\r\n    run->bytes = bytes;",
     "run->base = bytes;\r\n    run->bytes = base;"),
    ("ask for a non-SG stream", "p->Transfers, p->Packets, 1,", "p->Transfers, p->Packets, 0,"),
    ("put the table ahead of the pipe", "&pipe, &table, &boundary", "&table, &pipe, &boundary"),
    ("skip the last DMA block", "i < p->Transfers", "i + 1 < p->Transfers"),
    ("charge a transfer to the heap", "block->kind = RDCU_CAM_DMA;", "block->kind = RDCU_CAM_HEAP;"),
    ("size DMA from the packet", "block->bytes = p->TransferBytes;", "block->bytes = p->PacketBytes;"),
    ("halve DMA alignment", "block->align = 4096;", "block->align = 2048;"),
    ("omit the DMA boundary", "block->boundary = boundary;", "block->boundary = 0;"),
    ("charge a dynamic table at six transfers", "p->Transfers > CAM_CORE_XFERS", "p->Transfers >= CAM_CORE_XFERS"),
    ("charge a dynamic table at 32 packets", "p->Packets > CAM_CORE_PACKETS_HS", "p->Packets >= CAM_CORE_PACKETS_HS"),
    ("require both dynamic table thresholds", "p->Transfers > CAM_CORE_XFERS || p->Packets > CAM_CORE_PACKETS_HS",
     "p->Transfers > CAM_CORE_XFERS && p->Packets > CAM_CORE_PACKETS_HS"),
    ("charge a dynamic table to DMA", "kind = RDCU_CAM_CLASS;", "kind = RDCU_CAM_DMA;"),
    ("omit the descriptor bytes", "128UL + p->Packets", "p->Packets"),
    ("charge only one transfer's table", "p->Transfers * (128UL", "(128UL"),
]

def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    altpar.add_arguments(ap)
    ap.add_argument("--src", required=True)
    ap.add_argument("--work", required=True)
    ap.add_argument("cmd", nargs=argparse.REMAINDER)
    a = ap.parse_args()
    a.work = os.path.abspath(a.work)
    cmd = a.cmd[1:] if a.cmd and a.cmd[0] == "--" else a.cmd
    if not cmd:
        sys.exit("camprltr: no compile command")
    with open(a.src, "rb") as f:
        text = f.read().decode("ascii")
    def one(item):
        n, (what, old, new) = item
        if text.count(old) != 1:
            print("camprltr: %d (%s): its text occurs %d times in %s"
                  % (n, what, text.count(old), a.src))
            return 1
        d = os.path.join(a.work, "a%02d" % n)
        os.makedirs(d, exist_ok=True)
        src = os.path.join(d, "rdcucamp.c")
        with open(src, "wb") as f:
            f.write(text.replace(old, new).encode("ascii"))
        exe = os.path.join(d, "camprmod.exe" if os.name == "nt" else "camprmod")
        c = [x.replace("{src}", src).replace("{inc}", d).replace("{exe}", exe) for x in cmd]
        r = altpar.run(c, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, cwd=d)
        if r.returncode != 0:
            print("camprltr: %d (%s): the build failed:\n%s"
                  % (n, what, r.stdout.decode("ascii", "replace")))
            return 1
        r = altpar.run([exe], stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        out = r.stdout.decode("ascii", "replace")
        fails = [ln for ln in out.splitlines() if ln.startswith("FAIL")]
        if r.returncode != 1 or not fails:
            print("camprltr: %d (%s): camprmod did not report a failed check" % (n, what))
            print(out)
            return 1
        else:
            print("camprltr: %d (%s): failed as it must, %s"
                  % (n, what, fails[0]))
        return 0

    rcs = altpar.run_ordered(one, list(enumerate(ALTERATIONS, 1)), altpar.jobs_from(a))
    if rcs is None:
        sys.exit(130)
    bad = sum(1 for r in rcs if r)
    print("camprltr: %d altered copies, %d not failed as they must" % (len(ALTERATIONS), bad))
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
