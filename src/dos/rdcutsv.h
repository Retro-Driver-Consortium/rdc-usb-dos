/* rdcutsv.h - RDCUCORE.BIN: the DOS host's handle of rdc-usb-core's host
   contract for the handles of rdcutbt.h alone, the connection manager's and
   the hot plug's (design record 0034, section 3.1; question 819, and
   questions 873 to 880 as built). rdcutsv.c gives the twenty services those
   handles call over it.

   Written new in rdc-usb-dos; not from WINUSB. For the units on the contract
   only: it includes rdc-usb-core's rdcuhost.h and rdcutbt.h by the include
   path, with angle brackets, so that src/dos's own rdcucpu.h, which a quoted
   name would find first beside this file, is never read (question 873). */
#ifndef RDCUTSV_H
#define RDCUTSV_H

#include <rdcuhost.h>
#include <rdcutbt.h>
#include "rdcuplt.h"

#if !defined(RDCU_CONTRACT_VERSION) || !defined(RDCUTBT_H)
#error "rdcutsv.h: the include path needs src/include of rdc-usb-core, not src/dos"
#endif

#define RDCU_TSV_MAGIC      0x56535452UL    /* 'RTSV' */
#define RDCU_TSV_CM         1UL             /* a connection manager's handle: one host interface */
#define RDCU_TSV_HP         2UL             /* the hot plug's handle: its grant */

/* The step of RdcuSvcClockMs, stated as RDCU_TBT_START.ClockResolutionMs:
   rdcu_plt_ms counts whole milliseconds. */
#define RDCU_TSV_CLOCK_RES_MS   1UL

/* A stall of an inline wait between two of its looks (as rdcuos.c's waits) */
#define RDCU_TSV_STALL_US       50UL

/* The handle (question 919): a structure of its own, given to the core as
   RDCU_HOST * (rdcuhost.h: the host "casts a pointer of its own to
   RDCU_HOST *"), so that an image on the contract has one struct RdcuHost,
   its controllers' (record 0002, section 4.47). Its first member is the
   magic, read alone by rdcu_tsv_is. */
struct rdcu_tsv_host {
    RDCU_U32            Magic;
    RDCU_U32            Kind;           /* RDCU_TSV_CM or RDCU_TSV_HP */
    RDCU_U32            Loc;            /* CM: its function, RDCU_PLT_LOC's form */
    volatile RDCU_U32   Cancel;         /* the cancel word: RDCU_CANCEL_* */
    volatile RDCU_U32   Wake;           /* RdcuSvcWakeWork, or the cancel word set: read and cleared by the host */
    struct rdcu_ctx    *Ctx;            /* the handle's work context */
    RDCU_U32            DmaKept;        /* RdcuSvcDmaKeep was called */
    RDCU_U32            Ports[RDCU_PCIHP_PORTS_MAX];    /* HP: the ports granted */
    RDCU_U32            PortCount;
    /* the figures, for the log */
    RDCU_U32            Sleeps, Parks, Stalls, Polls;
    RDCU_U32            OffContext;     /* waits made off the handle's own context: stalled, never parked */
    RDCU_U32            Refused;        /* configuration accesses refused (outside the reach, or a bad length) */
    RDCU_U32            LogDropped;
};
typedef struct rdcu_tsv_host RDCU_TSV_HOST;

/* The handle as the core is given it, and back */
#define RDCU_TSV_H(p)       ((RDCU_HOST *)(void *)(p))
#define RDCU_TSV_OF(h)      ((RDCU_TSV_HOST *)(void *)(h))

/* Whether a handle the core gives a service is one of these: its first
   four bytes, copied as bytes, are RDCU_TSV_MAGIC. A host whose image
   holds other handles (the contract build's controllers, record 0002,
   section 4.47) keeps a different magic first in each (question 919). */
int rdcu_tsv_is(const RDCU_HOST *h);

/* The services' names (question 919). In the seam build this unit defines
   the twenty services under the contract's names. In a build on the
   contract (RDCU_ON_CONTRACT) the host's rdcusvc.c defines every service of
   the image once: each of the eleven that take a handle gives a handle of
   this kind to the name below, and the nine that take none are its own,
   their fine count and exchange those of rdcu_tsv_fine and rdcu_tsv_xchg;
   this unit then defines the eleven under these names and none of the
   nine. */
#if defined(RDCU_ON_CONTRACT)
#define RDCU_TSV_SVC(pub, own)  own
#else
#define RDCU_TSV_SVC(pub, own)  pub
#endif
void *rdcu_tsv_svc_dma_alloc(RDCU_HOST *host, RDCU_SIZE size, RDCU_SIZE align, RDCU_SIZE boundary,
                             RDCU_DEVADDR *devaddr);
void rdcu_tsv_svc_dma_free(RDCU_HOST *host, void *p, RDCU_SIZE size);
void rdcu_tsv_svc_dma_keep(RDCU_HOST *host);
RDCU_STATUS rdcu_tsv_svc_pci_read(RDCU_HOST *host, RDCU_U32 offset, void *buffer, RDCU_U32 length,
                                  RDCU_U32 *moved);
RDCU_STATUS rdcu_tsv_svc_pci_write(RDCU_HOST *host, RDCU_U32 offset, const void *buffer, RDCU_U32 length,
                                   RDCU_U32 *moved);
RDCU_STATUS rdcu_tsv_svc_pci_read_at(RDCU_HOST *host, RDCU_U32 bus, RDCU_U32 device, RDCU_U32 function,
                                     RDCU_U32 offset, void *buffer, RDCU_U32 length, RDCU_U32 *moved);
RDCU_STATUS rdcu_tsv_svc_pci_write_at(RDCU_HOST *host, RDCU_U32 bus, RDCU_U32 device, RDCU_U32 function,
                                      RDCU_U32 offset, const void *buffer, RDCU_U32 length, RDCU_U32 *moved);
RDCU_U32 rdcu_tsv_svc_sleep(RDCU_HOST *host, RDCU_U32 ms);
RDCU_U32 rdcu_tsv_svc_wait_cancelled(RDCU_HOST *host);
void rdcu_tsv_svc_wait_cancel(RDCU_HOST *host, RDCU_U32 reason);
void rdcu_tsv_svc_wake_work(RDCU_HOST *host);

/* The 386's XCHG with a memory operand: the old value, a full barrier
   (rdcuhost.h, RdcuSvcAtomicXchg). Defined in both builds. */
RDCU_U32 rdcu_tsv_xchg(volatile RDCU_U32 *p, RDCU_U32 v);

/* The handle made ready: kind, its function's location (CM) and its work
   context, which the host has made (rdcu_ctx_new) of the size the handle's
   creation states. Nothing is touched. */
void rdcu_tsv_init(RDCU_HOST *host, RDCU_U32 kind, RDCU_U32 loc, struct rdcu_ctx *ctx);

/* The hot plug's grant: count ports (RDCU_PCIHP_LOC's form), at most
   RDCU_PCIHP_PORTS_MAX. RDCU_E_PARAM, nothing kept, for more or for a CM's
   handle. */
RDCU_STATUS rdcu_tsv_grant(RDCU_HOST *host, const RDCU_U32 *ports, RDCU_U32 count);

/* Whether the location is in the grant's reach: a granted port, or a
   function on a bus from a granted port's secondary to its subordinate
   bus, as the port's dword 18h reads now (record 0059, section 6.2). */
int rdcu_tsv_reach(const RDCU_HOST *host, RDCU_U32 loc);

/* RdcuSvcDmaAlloc's alignment, in whole pages: align and the boundary
   held by aligning the block to its own size rounded up to a power of two,
   which it then does not cross (as rdc-usb-core's usbhsvc.h does on the
   contract); 0 for a block larger than the boundary, or an align or
   boundary that is not a power of two. */
RDCU_U32 rdcu_tsv_dma_align(RDCU_U32 size, RDCU_U32 align, RDCU_U32 boundary);

/* The fine count of RdcuSvcClockFine: the time base's 32 bits made 64 by
   counting its wraps at each reading. A reading more than one wrap after
   the last misses the wraps between, so the count runs slow, never fast
   (rdcutbt.h, "The fine count"). */
/* (struct rdcu_tsv_fine: rdcuplt.h) */
void rdcu_tsv_fine(struct rdcu_tsv_fine *f, RDCU_U32 ticks, RDCU_U32 *lo, RDCU_U32 *hi);

/* RDCU_TBT_START.FineRate: the time base's ticks a millisecond, rounded up
   (rdcu_plt_khz). */
RDCU_U32 rdcu_tsv_fine_rate(void);

#endif /* RDCUTSV_H */
