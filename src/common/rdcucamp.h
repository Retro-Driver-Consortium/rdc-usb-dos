/* Camera admission estimates and allocator inputs (design record 0036). */
#ifndef RDCUCAMP_H
#define RDCUCAMP_H

#include "rdcuclac.h"
#include "rdcuvdco.h"

/* The video core's settings this host passes in RDCUVD_HOSTCFG: the time
   queued ahead (QueueMs) and the isochronous transfer limit (XferMax). The
   preview plans with the same two. Admission needs 98 ms on EHCI; 8 ms of
   restart lead and one transfer come on top. A transfer below 64 KB comes
   from the heap only, one of 64 KB from pages too: 29 transfers of 32
   packets fall short of 120 ms, so the core doubles a 1,024-byte
   alternate's packets to 64 and takes 15 of them, and a 2,048-byte one,
   held to 32 by the largest transfer, takes 29, 116 ms (design record
   0036). */
#define RDCU_CAM_QUEUE_MS 120
#define RDCU_CAM_XFER_MAX 29

/* What the target is held to (camprmod.c, target_fits): the lateness of a
   service on this host, which admission adds the pipe's lead and the time to
   submit to; the restart lead; and the packets an xHCI pipe is to grant at
   125 us. */
#define RDCU_CAM_LATENESS_US 93000UL
#define RDCU_CAM_RESTART_US 8000UL
#define RDCU_CAM_XHCI_PACKETS 1024UL
/* The packets the pinned core grants an xHCI pipe at most: 1,024 at an
   interval of 125 us. At a longer one it aims for 512 at most, and for the two
   TRBs a packet of a camera's pipe its ring of 1,024 TRBs gives 510
   (xhci_cfgctl.c, hcdCfgIsoDeepGrant). The planner takes the first for both: no plan of RDCU_CAM_QUEUE_MS holds more than 510 packets
   250 us or more apart. */
#define RDCU_CAM_XHCI_MOST 1024UL

/* The controller cores' own allocations for one pipe, which the core takes
   at the alternate's selection, before the adapter's, or for a bulk pipe
   after them. For a bulk pipe and an isochronous one on UHCI, OHCI or behind
   a hub's translator, heap bytes; their descriptors come from the core's DMA
   pool, which keeps its pages, and are not counted. For a high-speed
   isochronous one on EHCI, a descriptor and 8 bytes of heap for each packet
   of its grant, the deep queue only where RDCU_CAM_EHCI_RESERVE pages stay
   free. For one on xHCI, heap bytes and one ring in a 64 KB window: at most
   10 pages with the ring pad for 1,024 packets, or RDCU_CAM_XHCI_LEAST for
   the 512 that are enough from an interval of 250 us. poolsplit.py holds
   these to the pinned cores' sources. */
#define RDCU_CAM_PIPE_HEAP 8192UL
#define RDCU_CAM_EHCI_HEADER 256UL
#define RDCU_CAM_EHCI_USUAL 128UL
#define RDCU_CAM_EHCI_MOST 2048UL
#define RDCU_CAM_EHCI_PAGE 32UL     /* descriptors in a page */
#define RDCU_CAM_EHCI_RESERVE 50UL
#define RDCU_CAM_XHCI_HEAP 75104UL
#define RDCU_CAM_XHCI_RING 40960UL
#define RDCU_CAM_XHCI_OWN 16384UL   /* without the setting: 512 TRBs, doubled by the ring pad */
#define RDCU_CAM_XHCI_LESS 512UL
#define RDCU_CAM_XHCI_LEAST 20480UL
/* The requests of the cores but xHCI's: one at the pipe's open and one more
   for each transfer first submitted, with 12 bytes for each packet. */
#define RDCU_CAM_REQUEST 192UL
#define RDCU_CAM_REQUEST_PACKET 12UL
/* xHCI's node for each transfer submitted. */
#define RDCU_CAM_XHCI_NODE 192UL
/* The heap a class core's large block leaves while the pages have a run for
   it, and the run of pages it leaves while the heap has one (rdcuos.c,
   rdcu_big_alloc). */
#define RDCU_CAM_HEAP_KEEP 32816UL
#define RDCU_CAM_PAGES_KEEP 16UL

enum { RDCU_CAM_HC_UHCI, RDCU_CAM_HC_OHCI, RDCU_CAM_HC_EHCI, RDCU_CAM_HC_XHCI };

#define RDCU_CAM_BLOCKS 6

struct rdcu_cam_run;
struct rdcu_cam_block;
struct rdcu_cam_budget;

struct rdcu_cam_plan_ops {
    RDCUCL_STATUS (*stream_info)(RDCUCL_PIPE *, RDCU_ISO_INFO *, ULONG *);
    void (*stream_bytes)(ULONG, ULONG, ULONG, int, ULONG *, ULONG *, ULONG *);
    unsigned (*pool_runs)(int, void *, unsigned,
                          void (*)(void *, unsigned, ULONG, ULONG));
    unsigned (*pool_entries)(void);
};

struct rdcu_cam_plan_scratch {
    struct rdcu_cam_run *heap, *pages;
    unsigned heap_capacity, page_capacity;
    /* Room for RDCU_CAM_XFER_MAX transfer blocks and RDCU_CAM_BLOCKS others. */
    struct rdcu_cam_block *blocks;
};

/* The video core's isochronous transfer count for a queue of queue_ms with
   transfers of *packets packets of service_us each, doubling *packets up to
   max_packets where the transfer limit leaves the queue short. *packets is
   at least 1. A mirror of the core's IsoTransfers (rdcucamp.c). */
ULONG rdcu_cam_iso_transfers(ULONG queue_ms, ULONG xfer_max, ULONG service_us,
                             ULONG max_packets, ULONG *packets);
/* a x b > c x d, each product to 64 bits. */
int rdcu_cam_product_above(ULONG a, ULONG b, ULONG c, ULONG d);
/* Returns 256 when the control interface has no matching streaming interface. */
unsigned rdcu_cam_stream_iface(const UCHAR *vc, const UCHAR *cfg, const UCHAR *end);
/* max_transfer: the largest transfer, 0 for none. hc and queue_ms as below:
   what the controller's core grants a pipe bounds the plan's queue. */
RDCUCL_STATUS rdcu_cam_plan_preview(const RDCU_DEV_INFO *di, unsigned vs,
                                    const WINUSB_VID_START *in,
                                    const WINUSB_VID_FORMAT *format,
                                    const WINUSB_VID_FRAME *frame,
                                    ULONG max_transfer, unsigned hc, ULONG queue_ms,
                                    RDCUVD_PLAN *p);
ULONG rdcu_cam_image_bytes(ULONG packet);
/* The time queued ahead the preview plans with and the lateness it and the
   budget assume, until the next call: DOS's until the first one. */
void rdcu_cam_timing(ULONG queue_ms, ULONG late_us);
/* hc: RDCU_CAM_HC_*. queue_ms: RdcUsbIsoQueueMs, the cores' isochronous
   queue setting. */
RDCUCL_STATUS rdcu_cam_plan_budget(const struct rdcu_cam_plan_ops *ops,
                                   const struct rdcu_cam_plan_scratch *scratch,
                                   const RDCUVD_PLAN *p, int negotiated,
                                   unsigned hc, ULONG queue_ms, struct rdcu_cam_budget *b);

#endif
