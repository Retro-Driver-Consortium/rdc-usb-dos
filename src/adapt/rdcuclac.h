/*
 * rdcuclac.h - the adapter of the class-driver contract's lower edge
 * (src/include/rdcuclle.h) over rdc-usb-core's host contract (rdcuhost.h,
 * its device layer, contract 0.14 or later): what a host that links class
 * cores with rdc-usb-core calls besides the RdcuCl operations themselves
 * (design record 0008, sections 2, 3.1, 8, 18 and 21; roadmap task 1.3).
 * The adapter is rdcuclad.c.
 *
 * DRAFT, as rdcuclle.h is (draft 0.3). Includes rdcuhost.h and rdcuclle.h.
 * A class core includes neither this file nor rdcuhost.h.
 *
 * Its first form, over rdc-usb-core's interim seam (rdcuclac.c, chosen by
 * the build switch RDCU_ON_CONTRACT of record 0008, section 18), was
 * removed with the seam (rdc-usb-core's record 0056, step 11): the
 * contract form is the only one, whether or not the switch is defined.
 *
 * Copyright (c) 2026 Retro Driver Consortium
 */

#ifndef RDCUCLAC_H
#define RDCUCLAC_H

#include "rdcuhost.h"
#include "rdcuclle.h"

/* What a host of rdc-usb-core's host contract calls besides the RdcuCl
   operations (record 0008, section 18; rdcuclad.c). Every
   handle of the core it is given (RDCU_HOST, RDCU_DEV) is the one the core
   gave the host in its presentation upcall. Context words are rdcuclle.h's. */

/* The largest class transfer, RDCUCL_Q_MAX_TRANSFER: the adapter splits a
   transfer into the core's own (RDCU_DEV_INFO.MaxTransfer), so the answer
   is 64 KB, as the adapter's first form answered (record 0008, section
   3.9). An isochronous transfer goes to the core whole: a function with an
   isochronous endpoint gets the core's own limit where that is smaller. */
#define RDCUCL_AC_MAX_TRANSFER      0x10000UL

/* The most transfers a core may state at RdcuClPipeOpen; one slot each,
   with a bounce buffer of its own, allocated at the open. */
#define RDCUCL_AC_SLOTS_MAX         64UL

/* The most packets of one isochronous transfer a core may state
   (RDCUCL_PIPE_CAPS.MaxPackets), so that the open's sizes cannot wrap. */
#define RDCUCL_AC_PACKETS_MAX       1024UL

/* RdcuClAcBind's class flags: the function is every interface of the
   attach's class numbered below 32 (the rule of the interim seam's
   USB_CLASS_CLAIMS_ALL, record 0008, section 3.1). */
#define RDCUCL_AC_CLAIMS_ALL        0x00000001UL
/* Include an explicitly selected companion interface, even if its class
   differs. The caller must have found the pair in the configuration. */
#define RDCUCL_AC_HAS_COMPANION     0x00000002UL
/* Allow a caller to distinguish an owned companion from other failures. */
#define RDCUCL_AC_TRY_COMPANION     0x00000004UL
#define RDCUCL_AC_COMPANION_OWNED   (-17L)
#define RDCUCL_AC_COMPANION_SHIFT   8
#define RDCUCL_AC_CLAIMS_COMPANION(ifn) \
    (RDCUCL_AC_HAS_COMPANION | ((ULONG)(ifn) << RDCUCL_AC_COMPANION_SHIFT))

/* Makes the RDCUCL_DEV of one function of a device the core presented:
   host and dev the presentation's, iface an interface descriptor inside
   RDCU_DEV_INFO.Config (end, when not NULL, a bound below the
   configuration's end), the set by the rule of RDCUCL_AC_CLAIMS_ALL (record
   0008, section 3.1) or the explicit companion. RDCUCL_E_PARAM:
   an interface not in the configuration, or a set that shares an interface
   with a function already bound; RDCUCL_E_BUSY: a reset of the device runs;
   RDCUCL_E_GONE: the device's absence has begun; RDCUCL_E_NOMEM.
   With RDCUCL_AC_TRY_COMPANION, an overlap confined to a distinct
   companion returns RDCUCL_AC_COMPANION_OWNED before the bind.
   Context: work. */
RDCUCL_STATUS RdcuClAcBind(RDCU_HOST *host, RDCU_DEV *dev, const UCHAR *iface,
                           const UCHAR *end, ULONG class_flags, RDCUCL_DEV **out);

/* Extend a function's interface set during Attach, before opening pipes.
   The caller supplies interface numbers from the current configuration.
   No bits are added if another function owns any requested interface. */
RDCUCL_STATUS RdcuClAcClaimInterfaces(RDCUCL_DEV *dev, const ULONG mask[8]);

/* As Bind, with an optional same-length configuration view for DevInfo.
   BindView takes ownership of a non-NULL view only on success. */
RDCUCL_STATUS RdcuClAcBindView(RDCU_HOST *host, RDCU_DEV *dev, const UCHAR *iface,
                               const UCHAR *end, ULONG class_flags, UCHAR *view, RDCUCL_DEV **out);

/* A single interface already walked by the presentation code. Bind
   checks the snapshot again before using that descriptor. */
RDCUCL_STATUS RdcuClAcBindCollected(RDCU_HOST *host, RDCU_DEV *dev, const UCHAR *iface,
                                   const RDCU_DEV_INFO *snapshot, RDCUCL_DEV **out);

#define RDCUCL_AC_UAS_ENDPOINTS 4
typedef struct RdcuClAcUasConfig {
    /* an endpoint, its SuperSpeed companion, its pipe usage */
    UCHAR Bytes[9 + 9 + RDCUCL_AC_UAS_ENDPOINTS * (7 + 6 + 4)];
    UCHAR Length;
    UCHAR Offset[RDCUCL_AC_UAS_ENDPOINTS];
    const UCHAR *Endpoint[RDCUCL_AC_UAS_ENDPOINTS];
} RDCUCL_AC_UAS_CONFIG;

/* Publish the collected alternate for the pinned UAS engine.
   The caller keeps config until engine detach. NULL restores the
   original configuration for native fallback. */
void RdcuClAcUasView(RDCUCL_DEV *dev, const RDCUCL_AC_UAS_CONFIG *config);

/* Watch admission of OUT on this function with the command's private
   buffer. NULL stops watching and returns whether it was admitted. */
BOOLEAN RdcuClAcWatchOut(RDCUCL_DEV *dev, const void *buffer);

/* Frees a function after the core's detach has returned: every pipe still
   open closed as RdcuClPipeClose closes it (no call of the core once the
   device's absence has ended), a pipe with a kept or orphaned slot kept
   for the rest of the run. Refused (nothing done) while a reset of the
   device runs, unless the device's absence has begun inside it.
   Context: work. May wait. */
void RdcuClAcUnbind(RDCUCL_DEV *dev);

/* Refuse bulk IN submissions for this function until released. The
   caller must hold a live function and arrange for the class to retry. */
void RdcuClAcHoldBulkIn(RDCUCL_DEV *dev, BOOLEAN hold);
/* End every bulk or interrupt IN transfer submitted on the pipe so far as
   cancelled, with no bytes, even one the device completes before the
   cancel reaches it (record 0016, section 14.4: a session boundary).
   The caller must serialize the worker with completions so none run alongside it. */
void RdcuClAcFenceInput(RDCUCL_PIPE *pipe);

/* A function's reset entries (record 0008, section 3.8; question 70). */
typedef struct RdcuClAcResetOps {
    void          (*Begin)(PVOID ctx);
    RDCUCL_STATUS (*Restore)(PVOID ctx);
    void          (*End)(PVOID ctx, RDCUCL_STATUS result);
} RDCUCL_AC_RESET_OPS;

RDCUCL_STATUS RdcuClAcSetReset(RDCUCL_DEV *dev, const RDCUCL_AC_RESET_OPS *ops, PVOID ctx);

/* The host is about to enter the function's Detach (record 0002, section
   11; record 0008, section 22; roadmap question 1030): the function marked, from then until its unbind RdcuClDevReset of
   any function of its device answering RDCUCL_E_BUSY, and a reset the
   host makes itself, begun later, entering none of its entries (the three
   upcalls pass over it). RDCUCL_E_BUSY while a reset of its device runs
   and the device's absence has not begun inside it (the reset's entries
   of the function may still come, and are entered to the end), so that
   the host owes the detach and asks again once the reset has returned;
   RDCUCL_OK otherwise. RDCUCL_E_PARAM: not a bound function.
   Context: work. */
RDCUCL_STATUS RdcuClAcDetachBegin(RDCUCL_DEV *dev);

/* A port reset's three upcalls (rdcuhost.h, RdcuSvcDevResetBegin, Restore
   and End), for the host to call from its own definitions of them: each
   runs the reset entries of every function bound on dev, Begin in the
   order bound with the function that asked the reset last, Restore in the
   order bound, stopping at the first that fails, End each with the
   result. Restore and End first make every pipe of the device's functions
   invalid, as the core has closed them, a transfer the core still holds
   claimed kept. A device the adapter has no function of: nothing done,
   RDCU_OK.
   Context: work, inside RdcuDevReset. May wait. */
void RdcuClAcResetBegin(RDCU_DEV *dev);
RDCU_STATUS RdcuClAcResetRestore(RDCU_DEV *dev);
void RdcuClAcResetEnd(RDCU_DEV *dev, RDCU_STATUS status);

/* A device's absence notice (rdcuhost.h, RdcuSvcDevAbsent), bracketing
   the host's detach of the functions bound on it. Begin: from here a
   function's unbind is allowed even inside a reset of the device, and
   every operation of the device but the close, the cancel and the reads
   answers RDCUCL_E_GONE. End, before the upcall returns: the core's
   handles of the device are no longer used; a pipe left open is closed by
   the core, whose callbacks still reach the adapter until the function's
   unbind.
   Context: work, inside the absence upcall. */
void RdcuClAcAbsentBegin(RDCU_DEV *dev);
void RdcuClAcAbsentEnd(RDCU_DEV *dev);

/* For the host's RdcuSvcXferKept: RDCU_TRUE when xfer is the adapter's,
   which then completes the class transfer it carries with RDCUCL_E_KEPT
   (the drain rule) unless a drain claimed it first; RDCU_FALSE when it is
   another owner's, nothing done.
   Context: deferred, work. */
RDCU_BOOL RdcuClAcXferKept(RDCU_XFER *xfer);

/* The contract's status as the class contract's: RDCU_E_* from -1 to -15
   have the same values (rdcuclle.h); RDCU_E_FRAME, a start frame refused,
   is RDCUCL_E_BAD_FRAME (record 0008, section 21); every other is
   RDCUCL_E_FAILED.
   Context: any. */
RDCUCL_STATUS RdcuClAcMapStatus(LONG status);

/* The most controllers RdcuClAcSetCtl keeps. */
#define RDCUCL_AC_CTLS_MAX          16UL

/* The isochronous slice (record 0008, section 21; questions 947 and 948).
   RdcuClAcSetCtl: the core's handle of the controller host is, ctl the
   RDCU_CTL RdcuCtlCreate gave, so that RdcuClBusFrame answers from
   RdcuCtlFrame on that controller's devices; ctl RDCU_NULL takes it back,
   before RdcuCtlDestroy. RDCUCL_E_PARAM: host RDCU_NULL; RDCUCL_E_NOMEM:
   RDCUCL_AC_CTLS_MAX are kept. A host that gives none still has the frame
   on a function with an isochronous pipe open, from the pipe's limits
   (RdcuPipeIsoInfo).
   Context: work. */
RDCUCL_STATUS RdcuClAcSetCtl(RDCU_HOST *host, RDCU_CTL *ctl);

/* The contract's pipe limits. Observe records service and refill timing
   for a data pipe without changing its scheduling. Work context. */
RDCU_STATUS RdcuClAcIsoInfo(RDCUCL_PIPE *pipe, RDCU_ISO_INFO *info, BOOLEAN observe);
extern ULONG RdcuClAcIsoLateMax, RdcuClAcIsoPassLate;
extern BOOLEAN RdcuClAcIsoEstimated;
void RdcuClAcIsoTiming(ULONG *late, ULONG *refill);

/* Completes the isochronous transfers the core refused at their submit
   for their start frame (RDCU_E_FRAME), which the adapter accepted: each
   RDCUCL_E_BAD_FRAME, every packet failed with it, in the order refused.
   The twin's tick (RdcuClChTick) calls it first; a drain of the
   transfer's pipe completes it before then. Nothing else to do: it
   returns.
   Context: deferred; lock not held. Never waits. */
void RdcuClAcDeferred(void);

/* Native BOT's private alternate-zero descriptor view. Work context. */
RDCUCL_STATUS RdcuClAcBotView(RDCUCL_DEV *dev, const UCHAR *iface, const UCHAR * const *endpoints);
void RdcuClAcWatchSelect(RDCUCL_DEV *dev, BOOLEAN enabled);
BOOLEAN RdcuClAcMaySelect(RDCUCL_DEV *dev);
BOOLEAN RdcuClAcKnownDefault(const RDCUCL_DEV *dev);
BOOLEAN RdcuClAcSelectOwed(const RDCUCL_DEV *dev);

/* The adapter's reservations before a stream opens, in allocation order. */
void RdcuClAcStreamBytes(ULONG bytes, ULONG slots, ULONG packets, int sg,
                        ULONG *pipe_bytes, ULONG *table_bytes, ULONG *boundary);

/* The limits of a stream already opened by the class and its reserved slots. */
RDCUCL_STATUS RdcuClAcStreamInfo(RDCUCL_PIPE *pipe, RDCU_ISO_INFO *iso, ULONG *slots);

/* How many isochronous pipes were refused RDCUCL_E_PARAM for a transfer of more
   bytes or packets than the controller takes, so that a host can tell that from
   another refusal of the same status inside a class core's start. Work context. */
ULONG RdcuClAcPipeLimits(void);

/* No pipe still owes a class completion, including retired pipes. */
BOOLEAN RdcuClAcSevered(const RDCUCL_DEV *dev);

/* A stream query answered fewer than 2, or an open was refused with the
   endpoint as it was, since this was last asked, and no alternate setting
   failed to be selected after it. */
BOOLEAN RdcuClAcStreamsRefused(RDCUCL_DEV *dev);

/* A core has retained a transfer from any pipe of this function. */
BOOLEAN RdcuClAcKept(const RDCUCL_DEV *dev);

#endif /* RDCUCLAC_H */
