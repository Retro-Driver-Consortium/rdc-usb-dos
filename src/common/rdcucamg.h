
/* The camera API's common glue (record 0036, step C2). */
#ifndef RDCUCAMG_H
#define RDCUCAMG_H

#include "rdcuapi.h"
#include "rdcuvdco.h"

#define RDCU_CAM_HEAP 0
#define RDCU_CAM_DMA  1
#define RDCU_CAM_CLASS 2
/* EHCI's isochronous ring, bytes the packets its core asks first; align the
   pages that must stay free beside it; boundary the packets it takes where
   those do not fit, 0 for none. */
#define RDCU_CAM_RING  3

struct rdcu_cam_run {
    ULONG base, bytes;
};

struct rdcu_cam_block {
    ULONG bytes, align, boundary;
    unsigned kind;
};

struct rdcu_cam_budget {
    ULONG lead_us, submit_us, queued_us;
    ULONG max_packets;          /* negotiated grant across the pipe and per request */
    struct rdcu_cam_run *heap, *pages;
    unsigned heap_count, page_count, page_capacity, entries;
    const struct rdcu_cam_block *extra;
    unsigned extra_count;
    int pool_short;             /* the pipe got the usual queue for want of pages */
    /* Heap the core takes for each transfer as it is first submitted, after
       the transfer buffers: its request, then the request's packet list. */
    ULONG request_bytes, list_bytes;
    ULONG reserved_transfers;   /* nonzero when the negotiated stream owns its blocks */
};

#define RDCU_CAM_NOTICE_POOL 0  /* the largest pool in KB, or 0 where the pool is that large */
#define RDCU_CAM_NOTICE_TIME 1
#define RDCU_CAM_NOTICE_IDLE 2
#define RDCU_CAM_NOTICE_GRANT 3

struct rdcu_cam_ops {
    void (*info)(RDCUCL_INST *, WINUSB_CAMERA *);
    RDCUCL_STATUS (*set_host)(RDCUCL_INST *, const RDCUVD_HOSTCFG *);
    /* RDCUCL_E_NOBW where the pipe was refused for its transfer's size. */
    RDCUCL_STATUS (*start)(RDCUCL_INST *, const WINUSB_VID_START *, WINUSB_VID_STATUS *);
    RDCUCL_STATUS (*stop)(RDCUCL_INST *);
    LONG (*read_frame)(RDCUCL_INST *, ULONG, UCHAR *, ULONG, WINUSB_VID_FRAME_HDR *);
    /* Build a mode estimate without opening the stream. */
    RDCUCL_STATUS (*preview)(RDCUCL_INST *, const WINUSB_VID_START *, RDCUVD_PLAN *);
    /* Supply writable scratch runs in allocator order, with physical page
       addresses. For the negotiated plan they describe the budget before
       this stream's allocations, so those allocations are counted once.
       Extra blocks follow the three frames, in allocation order: the
       controller core's (a bulk pipe's after the adapter's where the core
       opens it then), the adapter's pipe and its blocks, and the video
       core's dynamic transfer table, if needed.
       For a negotiated plan, supply the effective queue time and the packet
       grant. Convert pipe lead and completion-to-submit time to microseconds. */
    RDCUCL_STATUS (*budget)(RDCUCL_INST *, const RDCUVD_PLAN *, int negotiated,
                           struct rdcu_cam_budget *);
    void (*log)(int reason, ULONG value, ULONG granted_ms);
};

struct rdcu_cam_glue;

/* A host whose services come at another pace than DOS's (record 0036,
   section 13): none is DOS's one time ahead and lateness. */
struct rdcu_cam_queues {
    ULONG late_us;              /* the lateness of a service admission assumes */
    const unsigned short *ms;   /* the times ahead to try, longest first, 0 ends */
    int (*spare)(void);         /* nonzero: a stream's blocks left what must stay free */
    ULONG kept_pages;           /* the free run, in pages, the estimate keeps too */
};

struct rdcu_cam_slot {
    struct rdcu_cam_glue *glue;
    RDCUCL_INST *inst;
    struct rdcu_camdev dev;
    unsigned short stop_status;
    ULONG last_read;
    ULONG need_ms, granted_ms;  /* short controller grant on this start */
    int pool_short;             /* the estimate before this start found the pool short */
    int busy;
};

struct rdcu_cam_glue {
    const struct rdcu_cam_ops *ops;
    const struct rdcu_cam_queues *queues;
    ULONG pool_kb, pool_max_kb; /* the pool in use and the build's largest */
    ULONG (*clock)(void);
    struct rdcu_cam_slot slots[WINUSB_MAX_CAMS];
    WINUSB_CAMERA info;
};

/* Zero-initialize before setting ops and the pool's sizes. Calls are serialized on
   the host's worker, including attach and detach. The host owns the instance
   and stops issuing calls before it begins detaching the core. */
unsigned short rdcu_cam_attach(struct rdcu_cam_glue *, RDCUCL_INST *, USHORT usbdev);
void rdcu_cam_detach(struct rdcu_cam_glue *, RDCUCL_INST *);
unsigned short rdcu_cam_call(struct rdcu_cam_glue *, struct rdcu_apireq *, UCHAR *);

void rdcu_cam_service(struct rdcu_cam_glue *, int stopping);

/* Set by the host only in builds that can also stop an unread stream. */
extern struct rdcu_cam_glue *rdcu_api_camera;

#endif
