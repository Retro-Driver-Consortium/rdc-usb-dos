/* Host model of the camera's service pass (rdcu_cam_service, design record
 * 0036) on the real class binding (src/adapt/rdcuclch.c): the pass is what runs
 * the video core's work, a stream's recovery, and the detach left owed by a
 * camera pulled out while a call holds it. The adapter below the binding, the
 * controller core's services and the video core are stand-ins. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rdcuclac.h"
#include "rdcuclch.h"
#include "rdcuclen.h"
/* rdcuhost.h's codes of these names are the controller cores'; the camera glue
   answers the programming interface's. */
#undef RDCU_E_IO
#undef RDCU_E_BUSY
#include "rdcucamg.h"

#define CHECK(cond) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #cond); \
        exit(1); \
    } \
} while (0)

static unsigned live, works, detaches;
static int wake_from_reset;
static RDCUCL_HOST *bound;
static const RDCUCL_AC_RESET_OPS *reset_ops;
static PVOID reset_context;
static ULONG now;

/* ---- the controller core's services ---- */
void *RdcuSvcMemAlloc(RDCU_SIZE size) { ++live; return calloc(1, size); }
void RdcuSvcMemFree(void *p) { if (p) { --live; free(p); } }
void *RdcuSvcDmaAlloc(RDCU_HOST *h, RDCU_SIZE size, RDCU_SIZE align, RDCU_SIZE boundary,
                      RDCU_DEVADDR *address)
{
    (void)h; (void)align; (void)boundary;
    *address = 0;
    return RdcuSvcMemAlloc(size);
}
void RdcuSvcDmaFree(RDCU_HOST *h, void *p, RDCU_SIZE size) { (void)h; (void)size; RdcuSvcMemFree(p); }
RDCU_U32 RdcuSvcClockMs(void) { return now; }
RDCU_TOKEN RdcuSvcCtlLock(RDCU_HOST *h) { (void)h; return 0; }
void RdcuSvcCtlUnlock(RDCU_HOST *h, RDCU_TOKEN t) { (void)h; (void)t; }
RDCU_U32 RdcuSvcAtomicXchg(volatile RDCU_U32 *p, RDCU_U32 v)
{
    RDCU_U32 old = *p;
    *p = v;
    return old;
}
void RdcuSvcStall(RDCU_U32 us) { (void)us; }
RDCU_U32 RdcuSvcSleep(RDCU_HOST *h, RDCU_U32 ms) { (void)h; now += ms; return 0; }
void RdcuSvcWakeWork(RDCU_HOST *h) { (void)h; }
void RdcuSvcEventInit(RDCU_HOST *h, RDCU_EVENT *e, RDCU_U32 type) { (void)h; (void)e; (void)type; }
void RdcuSvcEventSet(RDCU_HOST *h, RDCU_EVENT *e) { (void)h; (void)e; }
void RdcuSvcEventReset(RDCU_HOST *h, RDCU_EVENT *e) { (void)h; (void)e; }
RDCU_U32 RdcuSvcEventWait(RDCU_HOST *h, RDCU_EVENT *e, RDCU_U32 ms)
{
    (void)h; (void)e; (void)ms;
    return 0;
}
RDCU_U32 RdcuSvcWaitCancelled(RDCU_HOST *h) { (void)h; return 0; }
RDCU_BOOL RdcuSvcLogLine(const char *line) { (void)line; return RDCU_TRUE; }

/* ---- the adapter below the binding ---- */
static int ac_dev;
RDCUCL_STATUS RdcuClAcBindView(RDCU_HOST *host, RDCU_DEV *dev, const UCHAR *iface,
                               const UCHAR *end, ULONG flags, UCHAR *view, RDCUCL_DEV **out)
{
    (void)host; (void)dev; (void)iface; (void)end; (void)flags; (void)view;
    *out = (RDCUCL_DEV *)&ac_dev;
    return RDCUCL_OK;
}
RDCUCL_STATUS RdcuClAcBindCollected(RDCU_HOST *host, RDCU_DEV *dev, const UCHAR *iface,
                                    const RDCU_DEV_INFO *snapshot, RDCUCL_DEV **out)
{
    (void)host; (void)dev; (void)iface; (void)snapshot;
    *out = (RDCUCL_DEV *)&ac_dev;
    return RDCUCL_OK;
}
void RdcuClAcUnbind(RDCUCL_DEV *dev) { (void)dev; }
void RdcuClAcHoldBulkIn(RDCUCL_DEV *dev, BOOLEAN hold) { (void)dev; (void)hold; }
RDCUCL_STATUS RdcuClAcSetReset(RDCUCL_DEV *dev, const RDCUCL_AC_RESET_OPS *ops, PVOID ctx)
{
    (void)dev;
    reset_ops = ops;
    reset_context = ctx;
    return RDCUCL_OK;
}
RDCUCL_STATUS RdcuClAcDetachBegin(RDCUCL_DEV *dev) { (void)dev; return RDCUCL_OK; }
void RdcuClAcAbsentBegin(RDCU_DEV *dev) { (void)dev; }
void RdcuClAcAbsentEnd(RDCU_DEV *dev) { (void)dev; }
void RdcuClAcDeferred(void) {}
RDCUCL_STATUS RdcuClDevReset(RDCUCL_DEV *dev, ULONG kind) { (void)dev; (void)kind; return RDCUCL_OK; }

/* ---- the video core ---- */
struct instance { RDCUCL_HOST *host; void *frame; };

static RDCUCL_STATUS stand_attach(RDCUCL_HOST *host, RDCUCL_DEV *dev, ULONG number,
                                  RDCUCL_INST **out)
{
    struct instance *u = (struct instance *)RdcuClMemAlloc(sizeof(*u));
    (void)dev; (void)number;
    CHECK(u);
    u->host = host;
    u->frame = RdcuClMemAlloc(100000UL);
    CHECK(u->frame);
    bound = host;
    *out = (RDCUCL_INST *)u;
    return RDCUCL_OK;
}
static void stand_detach(RDCUCL_INST *inst)
{
    struct instance *u = (struct instance *)inst;
    ++detaches;
    RdcuClMemFree(u->frame);
    RdcuClMemFree(u);
}
static ULONG stand_work(RDCUCL_INST *inst, ULONG *not_before)
{
    (void)inst; (void)not_before;
    ++works;
    return RDCUCL_WORK_IDLE;
}
static void stand_reset_end(RDCUCL_INST *inst, RDCUCL_STATUS result)
{
    (void)result;
    if (wake_from_reset) RdcuClWakeWork(((struct instance *)inst)->host);
}
const RDCUCL_CLASS RdcuVdClass = {
    RDCUCL_CONTRACT_VERSION, "video", NULL, 0, NULL, 0,
    stand_attach, stand_detach, stand_work, NULL, NULL, NULL, stand_reset_end, NULL, NULL
};

static ULONG clock_ms(void) { return now; }

static struct rdcu_cam_glue glue;
static const UCHAR iface[9] = { 9, 4, 0, 0, 0, 0x0E, 1, 0, 0 };

static void pass(int stopping)
{
    rdcu_cam_service(&glue, stopping);
}

static RDCUCL_HOST *attach(RDCU_DEV *dev)
{
    RDCUCL_HOST *host;
    CHECK(RdcuClChAttach(&RdcuVdClass, 0, (RDCU_HOST *)&glue, dev, iface, iface + 9,
                         &host) == RDCUCL_OK);
    CHECK(host == bound);
    return host;
}

/* A camera pulled out while a call holds its instance: the pass detaches it. */
static void pulled_during_call(void)
{
    static int device;
    RDCUCL_HOST *host = attach((RDCU_DEV *)&device);
    ULONG ticket;
    unsigned before = detaches;

    CHECK(RdcuClChHold(host));
    ticket = RdcuClChAbsent((RDCU_DEV *)&device);
    CHECK(ticket);
    pass(0);
    CHECK(detaches == before && !RdcuClChAbsentDone(ticket));   /* still held */
    RdcuClChRelease(host);
    pass(0);
    CHECK(detaches == before + 1);
    CHECK(RdcuClChAbsentDone(ticket));
    CHECK(!live);
}

int main(void)
{
    static int device;
    RDCUCL_HOST *host;
    unsigned before;

    glue.clock = clock_ms;
    host = attach((RDCU_DEV *)&device);
    pass(0);
    CHECK(works == 1);
    pass(0);
    CHECK(works == 1);                  /* nothing asked */

    /* a USB error: the core's completion asks for its recovery */
    RdcuClWakeWork(host);
    pass(0);
    CHECK(works == 2);

    /* a device reset: the core asks for the stream again at its end */
    CHECK(reset_ops);
    wake_from_reset = 1;
    reset_ops->Begin(reset_context);
    CHECK(reset_ops->Restore(reset_context) == RDCUCL_OK);
    reset_ops->End(reset_context, RDCUCL_OK);
    pass(0);
    CHECK(works == 3);

    before = detaches;
    RdcuClChDetach(&RdcuVdClass, (RDCU_DEV *)&device);
    CHECK(detaches == before + 1 && !live);

    pulled_during_call();               /* during a start */
    pulled_during_call();               /* during a stop of the stream */

    /* the driver's own stop runs no work: no stream is opened again */
    host = attach((RDCU_DEV *)&device);
    pass(0);
    before = works;
    RdcuClWakeWork(host);
    pass(1);
    CHECK(works == before);
    RdcuClChDetach(&RdcuVdClass, (RDCU_DEV *)&device);
    CHECK(!live);
    printf("camera service pass model passed\n");
    return 0;
}
