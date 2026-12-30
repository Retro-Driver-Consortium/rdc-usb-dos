//
// NVMe Driver for Windows 2000 - Header File
// Contains all defines, constants, and type definitions
//
/* rdcunvh.h - RDCUCORE.BIN: the NVMe command core's state and the services it
   asks of its host (design record 0052, sections 7 to 11).

   The queue state (NVME_QUEUE), the fields of the controller state the taken
   functions read, the page size, the doorbell base, the PCI command register's
   bits and the admin timeout arrived from rdc-nvmewin's src/nvmewin.h, commit
   0c68a6f3e21693f3febd2d0c21322ffcc4563567, by the range map
   scripts/arrival/nvme-ranges.json. The rest is written new in rdc-usb-dos: the
   services (register access, the stall that parks, time, the log; ScsiPort's
   calls in rdc-nvmewin), the pool pages the host gives, and the core's calls,
   which the DOS host (src/dos/rdcunvd.c) and the block glue
   (src/nvme/rdcunvb.c) make. The core calls no operating system, so its host
   test runs it on a model (tests/nvme).

   The source file states no notice of its own. rdc-nvmewin's LICENSE:

   BSD 3-Clause License

   Copyright (c) 2026, Atakan Gesmeli
   Copyright (c) 2026, Yeo Kheng Meng (Stor98)
   Windows 9x/NT4 port and changes (nvme9x/nvment): Copyright (c) SweetLow

   Redistribution and use in source and binary forms, with or without
   modification, are permitted provided that the following conditions are met:

   1. Redistributions of source code must retain the above copyright notice, this
      list of conditions and the following disclaimer.

   2. Redistributions in binary form must reproduce the above copyright notice,
      this list of conditions and the following disclaimer in the documentation
      and/or other materials provided with the distribution.

   3. Neither the name of the copyright holder nor the names of its
      contributors may be used to endorse or promote products derived from
      this software without specific prior written permission.

   THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
   AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
   IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
   DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE
   FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
   DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
   SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
   CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
   OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
   OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

   rdc-nvmewin's README, its section "License": Copyright (c) 2025 Dominik Behr
   (nvme2k), 2026 ages2001 (NVMENT).

   The lines written new: Copyright (c) 2026 Retro Driver Consortium. Original
   author: Yeo Kheng Meng. */
#ifndef RDCUNVH_H
#define RDCUNVH_H

#include "rdcunvme.h"

typedef void *PVOID;
typedef u8 BOOLEAN;
#define VOID void
#define IN
#define OUT
#define TRUE 1
#define FALSE 0
typedef union { ULONGLONG QuadPart; } PHYSICAL_ADDRESS;
#define NVME_PAGE_SIZE                      0x1000  // 4KB page size
#define NVME_PAGE_MASK                      (NVME_PAGE_SIZE-1)
#define NVME_PAGE_SHIFT                     12      // log2(NVME_PAGE_SIZE)
//
// PCI Command Register bits
//
#define PCI_ENABLE_IO_SPACE                 0x0001
#define PCI_ENABLE_MEMORY_SPACE             0x0002
#define PCI_ENABLE_BUS_MASTER               0x0004
#define PCI_INTERRUPT_DISABLE               0x0400  // Bit 10: Disable INTx interrupt assertion
//
// Doorbell registers (stride determined by CAP.DSTRD)
// (not defined in nvme.h as it's driver-specific)
//
#define NVME_REG_DBS        0x1000  // Doorbell base
//
// Timeouts
//
#define NVMEWIN_ADMIN_TIMEOUT_MS         5000    // synchronous admin commands
#define RDCUNV_IO_TIMEOUT_MS            10000   // read, write and flush
//
// NVMe Queue Pair
//
typedef struct _NVME_QUEUE {
    PVOID SubmissionQueue;
    PVOID CompletionQueue;
    PHYSICAL_ADDRESS SubmissionQueuePhys;
    PHYSICAL_ADDRESS CompletionQueuePhys;
    ULONG SubmissionQueueHead;   // Protected by SubmissionLock
    ULONG SubmissionQueueTail;   // Protected by SubmissionLock
    ULONG CompletionQueueHead;   // Monotonic counter, never wraps. Phase = (head >> QueueSizeBits) & 1. Protected by CompletionLock
    ULONG CompletionQueueTail;
    USHORT QueueSizeMask;        // QueueSize - 1, for index masking
    USHORT QueueId;
    USHORT QueueSize;
    UCHAR QueueSizeBits;         // log2(QueueSize), for phase calculation
    UCHAR Reserved;              // Padding for alignment
    ULONG Outstanding;           // I/O queue: commands submitted and not yet completed
    ULONG reserved2;
} NVME_QUEUE, *PNVME_QUEUE;
/* ---- status codes ---- */
#define RDCUNV_OK          0
#define RDCUNV_PARK        1    /* only from svc->stall: budget spent; the caller's stack is parked and resumed later */
#define RDCUNV_E_TIMEOUT  (-1)
#define RDCUNV_E_GONE     (-2)  /* a register read all ones */
#define RDCUNV_E_FATAL    (-3)  /* CSTS.CFS, or a reset that failed */
#define RDCUNV_E_IO       (-4)  /* the command completed with an error status */
#define RDCUNV_E_WPROT    (-5)  /* write-protected namespace / status */
#define RDCUNV_E_UNCERTAIN (-6) /* a write whose completion was lost */
#define RDCUNV_E_UNSUP    (-7)  /* the controller or namespace is not served (record 0052 section 3) */
#define RDCUNV_E_CHANGED  (-8)  /* identity differs after a reset */
#define RDCUNV_E_HANG2    (-9)  /* a second hang within 60 s: no reset, the disks go (section 10) */
#define RDCUNV_E_HALT     (-11) /* the host's stop asked before the enable: left disabled */
#define RDCUNV_E_NOMEM    (-10) /* the host could not give what a start needs (section 8) */

/* the stop's outcomes (record 0052, section 11) */
#define RDCUNV_OUT_CLEAN     0
#define RDCUNV_OUT_NOTCONF   1
#define RDCUNV_OUT_NOTFENCED 2
#define RDCUNV_OUT_GONE      3

/* why a namespace is not served (struct rdcunv_ns, reason) */
#define RDCUNV_NS_SERVED     0
#define RDCUNV_NS_META       1  /* its format has metadata */
#define RDCUNV_NS_PI         2  /* protection information */
#define RDCUNV_NS_SSIZE      3  /* a data size other than 512, 1,024, 2,048 or 4,096 */
#define RDCUNV_NS_FLBAS      4  /* an extended format index, or one above NLBAF */
#define RDCUNV_NS_LIMIT      5  /* past the limit of 4 a controller (question 1321) */
#define RDCUNV_NS_EMPTY      6  /* a size of 0 */

#define RDCUNV_MAXNS         4  /* namespaces served a controller (question 1321 (a)) */
#define RDCUNV_MAXSEEN       8  /* namespaces kept for the log and the tool, served or not */
#define RDCUNV_HANG_WINDOW_MS 60000UL

struct rdcunv_svc {             /* provided by the host */
    u32  (*rd32)(void *host, u32 off);
    void (*wr32)(void *host, u32 off, u32 val);
    void (*stall)(void *host, u32 us);  /* stalls within the call's budget, parks the work stack past it; returns when the time has passed */
    u32  (*ms)(void *host);             /* monotonic milliseconds */
    void (*log)(void *host, const char *fmt, ...);
    int  (*halt)(void *host);           /* 1 once the host is to stop it: no enable is begun (none: never) */
};
struct rdcunv_mem {             /* pool pages, provided by the host: linear pointer + physical address each */
    void *asq, *acq, *iosq, *iocq, *prp, *id;   u32 asq_pa, acq_pa, iosq_pa, iocq_pa, prp_pa, id_pa;   /* 4 KB each */
    void *bounce; u32 bounce_pa;                /* 64 KB, page aligned, physically contiguous */
};
struct rdcunv_ns {
    u32 nsid; u64 sectors; u32 ssize; u8 wprot; u8 served; u8 reason; u32 key, key2;
};

struct rdcunv_ctl {
    const struct rdcunv_svc *svc;
    void *host;
    struct rdcunv_mem mem;
    ULONG ControllerRegistersLength;                // Offset 0x24 (36)
    ULONGLONG ControllerCapabilities;               // Offset 0x28 (40) [8-byte aligned]
    ULONG Version;                                  // Offset 0x30 (48)
    ULONG DoorbellStride;                           // Offset 0x38 (56)
    USHORT MaxQueueEntries;                         // Offset 0x3C (60)
    NVME_QUEUE AdminQueue;                          // Offset 0x40 (64) - 56 bytes [8-byte aligned]
    NVME_QUEUE IoQueue;                             // Offset 0x78 (120) - 56 bytes [8-byte aligned]
    u32 IoQueuesAllocated;      /* 1: one I/O queue pair */
    u32 CapHi;                  /* CAP's upper half, read as its own 32-bit word */
    u32 ReadyMs;                /* CAP.TO: the disable's bound, and the enable's (section 9) */
    u32 EnableMs;               /* the enable's bound: CRTO.CRWMT where CAP.CRWMS, else CAP.TO */
    int LastRc;                 /* the last admin command's result */
    u16 SyncCid;                /* the command in flight, one at a time */
    u16 NextCid;
    u8  SyncDone;
    u8  Busy;                   /* a command submitted and not completed */
    u8  Gone;                   /* a register read all ones: nothing more is written */
    u8  Started;                /* the I/O queue pair exists */
    u8  Disabled;               /* CSTS.RDY read 0 after CC.EN 0: half of section 8's proof */
    u16 SyncStatus;             /* the completion's status field, phase removed */
    u32 SyncDw0;
    u32 MaxBytes;               /* section 3's transfer limit, bytes */
    u32 Rtd3eUs;
    u8  Vwc;                    /* Identify Controller VWC bit 0 */
    u8  Nwpc;                   /* NWPC bit 0 */
    u32 StopSeq;                /* counts rdcunv_stop_bound's calls: a wait sees a bound made shorter within its millisecond too */
    u32 StopBound, StopLeft, StopT0;    /* the stop under way: its caller's bound, what was left of it at StopT0 (rdcunv_stop_bound); 0 none */
    u8  NoWpq;                  /* its write protection state query timed out once: not asked again */
    u8  Mdts;
    u8  Hung;                   /* a hang seen, at HangMs */
    u8  HasDeadline;            /* every command gives up at DeadlineMs too (rdcunv_deadline) */
    u32 HangMs;
    u32 DeadlineMs;
    u32 Nn;
    char Model[41];
    char Serial[21];
    u8  SnRaw[20];
    int NsSeen;
    struct rdcunv_ns Ns[RDCUNV_MAXSEEN];
};

typedef struct rdcunv_ctl HW_DEVICE_EXTENSION, *PHW_DEVICE_EXTENSION;

u32  rdcunv_ctl_size(void);
int  rdcunv_attach(struct rdcunv_ctl *c, const struct rdcunv_svc *svc, void *host, u32 barlen, const struct rdcunv_mem *m);
int  rdcunv_quiet(struct rdcunv_ctl *c);   /* after the attach: CC.EN 0 and CSTS.RDY 0 waited, before the host lets it master the bus */
int  rdcunv_start(struct rdcunv_ctl *c);   /* on the controller's work stack: disable, queues, enable, Identify, I/O queues, namespaces, write protection */
int  rdcunv_ns_count(struct rdcunv_ctl *c);
int  rdcunv_ns_get(struct rdcunv_ctl *c, int i, struct rdcunv_ns *out);
void rdcunv_ids(struct rdcunv_ctl *c, char model[41], char serial[21]);
u32  rdcunv_max_sectors(struct rdcunv_ctl *c, u32 ssize);   /* section 3's limit, never 0 for a served controller */
int  rdcunv_rw(struct rdcunv_ctl *c, u32 nsid, u64 lba, u32 cnt, int write);  /* data in m->bounce; one command at a time */
int  rdcunv_flush(struct rdcunv_ctl *c, u32 nsid);
int  rdcunv_hang(struct rdcunv_ctl *c);    /* a hang seen: RDCUNV_OK where one reset may be made, RDCUNV_E_HANG2 within 60 s of the last */
int  rdcunv_reset(struct rdcunv_ctl *c);   /* section 10; RDCUNV_E_CHANGED if identity, size or format differs */
int  rdcunv_ready(struct rdcunv_ctl *c);   /* CSTS.RDY 1, CFS 0, not all ones, and started */
void rdcunv_stop_bound(struct rdcunv_ctl *c, u32 bound_ms, u32 left_ms); /* a stop's bound, its shares with it, where it is made shorter while it goes on */
int  rdcunv_stop(struct rdcunv_ctl *c, u32 bound_ms, int *outcome); /* section 11 shutdown+disable after the host has flushed */
int  rdcunv_stop_in(struct rdcunv_ctl *c, u32 bound_ms, u32 left_ms, int *outcome); /* the same, left_ms of bound_ms left */
void rdcunv_fence_now(struct rdcunv_ctl *c); /* section 11's direct fence: CC.EN 0, no wait (command register is the host's) */
void rdcunv_deadline(struct rdcunv_ctl *c, u32 ms_from_now); /* 0 clears: a stop's or a start's bound over its commands */
int  rdcunv_disabled(struct rdcunv_ctl *c); /* CSTS.RDY read 0 after CC.EN 0, read now where it was not yet (no wait) */

/* ---- inside the core: rdcunvc.c's calls for rdcunvs.c ---- */
ULONG NvmeReadReg32(IN struct rdcunv_ctl *DevExt, IN ULONG Offset);
VOID NvmeWriteReg32(IN struct rdcunv_ctl *DevExt, IN ULONG Offset, IN ULONG Value);
VOID NvmeWriteReg64(IN struct rdcunv_ctl *DevExt, IN ULONG Offset, IN ULONGLONG Value);
VOID NvmeRingDoorbell(IN struct rdcunv_ctl *DevExt, IN USHORT QueueId, IN BOOLEAN IsSubmission, IN USHORT Value);
VOID NvmeResetIoQueues(IN struct rdcunv_ctl *DevExt, IN BOOLEAN Clear);
int  rdcunv_cmd(struct rdcunv_ctl *c, PNVME_QUEUE q, PNVME_COMMAND cmd, u32 timeout_ms);
int  rdcunv_identify(struct rdcunv_ctl *c, u32 nsid, u32 cns);
int  rdcunv_create_io(struct rdcunv_ctl *c);
void rdcunv_reset_queues(struct rdcunv_ctl *c);
int  rdcunv_has_bytes(const u8 *p, u32 n);
void rdcunv_zero(void *p, u32 n);
void rdcunv_copy(void *d, const void *s, u32 n);
u32  rdcunv_crc32(u32 crc, const void *p, u32 n);

#endif
