/* The camera's class binding (design record 0036): attach and detach of the
 * video core's instances and the upward calls of the camera glue
 * (rdcucamg.c), one for the DOS image and the Windows 3.x camera part.
 *
 * All of it runs on the host's one worker. The video table is bound there too:
 * a call's hold lets an absence withdraw the listing before it detaches the
 * core. */
#include "rdcucamh.h"
#include "rdcuclcb.h"
#include "rdcuclut.h"
#include "rdcucmsg.h"

static const struct rdcu_camh_ops *host_ops;
static const struct rdcu_cam_plan_scratch *host_scratch;
static struct rdcu_cam_glue camera;
static struct {
    RDCUCL_HOST *host;
    UCHAR vs, hc;               /* RDCU_CAM_HC_* */
} cam_binding[WINUSB_MAX_CAMS];

static unsigned cam_index(RDCUCL_INST *inst)
{
    unsigned i;
    for (i = 0; i < WINUSB_MAX_CAMS; ++i)
        if (camera.slots[i].inst == inst) break;
    return i;
}

static RDCUCL_HOST *cam_hold(RDCUCL_INST *inst)
{
    unsigned i = cam_index(inst);
    RDCUCL_HOST *host = i < WINUSB_MAX_CAMS ? cam_binding[i].host : NULL;
    return host && host_ops->on_work() && RdcuClChHold(host) ? host : NULL;
}

static RDCUCL_STATUS cam_start(RDCUCL_INST *inst, const WINUSB_VID_START *in,
                              WINUSB_VID_STATUS *out)
{
    RDCUCL_HOST *host = cam_hold(inst);
    RDCUCL_STATUS rc;
    ULONG limits = RdcuClAcPipeLimits();
    if (!host) return RDCUCL_E_BUSY;
    rc = RdcuVdStart(inst, in, out);
    /* A pipe whose transfer has more packets than the controller grants, or
       more bytes than it takes, is refused before the plan is asked: the
       timing's refusal, where a wrong answer to the probe is not. */
    if (rc == RDCUCL_E_PARAM && RdcuClAcPipeLimits() != limits) rc = RDCUCL_E_NOBW;
    RdcuClChRelease(host);
    return rc;
}

static RDCUCL_STATUS cam_stop(RDCUCL_INST *inst)
{
    RDCUCL_HOST *host = cam_hold(inst);
    RDCUCL_STATUS rc;
    if (!host) return RDCUCL_E_BUSY;
    rc = RdcuVdStop(inst);
    RdcuClChRelease(host);
    return rc;
}

/* The frame interface has no control request. A work-stack caller can use
   the same lifetime hold for the video core's control entry. */
RDCUCL_STATUS rdcu_camh_control(RDCUCL_INST *inst, WINUSB_VID_CONTROL *ctl)
{
    RDCUCL_HOST *host = cam_hold(inst);
    RDCUCL_STATUS rc;
    if (!host) return RDCUCL_E_BUSY;
    rc = RdcuVdControl(inst, ctl);
    RdcuClChRelease(host);
    return rc;
}

void RdcuVdFrameReady(RDCUCL_HOST *host)
{
    /* The client polls by requesting a piece, with no blocked reader. */
    (void)host;
}

static RDCUCL_STATUS cam_preview(RDCUCL_INST *inst, const WINUSB_VID_START *in,
                                RDCUVD_PLAN *p)
{
    const WINUSB_VID_FORMAT *format = &camera.info.Format[in->Format];
    const WINUSB_VID_FRAME *frame = &format->Frame[in->Frame];
    RDCU_DEV_INFO di;
    ULONG most = RDCUCL_AC_MAX_TRANSFER;
    unsigned i = cam_index(inst);

    if (i == WINUSB_MAX_CAMS ||
        RdcuDevInfo(RdcuClChDev(cam_binding[i].host), &di) != RDCU_OK)
        return RDCUCL_E_GONE;
    /* The adapter's answer to the core (RDCUCL_Q_MAX_TRANSFER): an
       isochronous transfer is given to the controller's core whole. */
    if (di.MaxTransfer && di.MaxTransfer < most) most = di.MaxTransfer;
    return rdcu_cam_plan_preview(&di, cam_binding[i].vs, in, format, frame, most,
                                 cam_binding[i].hc, host_ops->queue_ms(), p);
}

static RDCUCL_STATUS cam_budget(RDCUCL_INST *inst, const RDCUVD_PLAN *p,
                               int negotiated, struct rdcu_cam_budget *b)
{
    struct rdcu_cam_plan_ops ops;
    unsigned i = cam_index(inst);
    if (i == WINUSB_MAX_CAMS) return RDCUCL_E_GONE;
    ops.stream_info = RdcuClAcStreamInfo;
    ops.stream_bytes = RdcuClAcStreamBytes;
    ops.pool_runs = host_ops->pool_runs;
    ops.pool_entries = host_ops->pool_entries;
    return rdcu_cam_plan_budget(&ops, host_scratch, p, negotiated, cam_binding[i].hc,
                                host_ops->queue_ms(), b);
}

static void cam_log(int reason, ULONG value, ULONG granted_ms)
{
    host_ops->log(reason, value, granted_ms);
}

static const struct rdcu_cam_ops cam_ops = {
    RdcuVdInfo, RdcuVdSetHost, cam_start, cam_stop, RdcuVdReadFrame,
    cam_preview, cam_budget, cam_log
};

static RDCUCL_STATUS cam_attach(RDCU_HOST *rhost, RDCU_DEV *dev, const UCHAR *iface,
                                const UCHAR *end)
{
    RDCUCL_HOST *host;
    RDCUCL_INST *inst;
    RDCU_DEV_INFO di;
    unsigned i, vs;
    USHORT usbdev = host_ops->usbdev(rhost, dev);
    RDCUCL_STATUS rc;

    for (i = 0; i < WINUSB_MAX_CAMS; ++i) {
        if (cam_binding[i].host && RdcuClChDev(cam_binding[i].host) == dev)
            return RDCUCL_CB_DECLINED;
    }
    for (i = 0; i < WINUSB_MAX_CAMS; ++i)
        if (!camera.slots[i].inst && !camera.slots[i].busy) break;
    if (i == WINUSB_MAX_CAMS || !usbdev) return RDCUCL_CB_DECLINED;
    if (RdcuDevInfo(dev, &di) != RDCU_OK || !di.Config) return RDCUCL_E_GONE;
    vs = rdcu_cam_stream_iface(iface, di.Config, end);
    if (vs == 256) return RDCUCL_CB_DECLINED;
    rc = RdcuClChAttach(&RdcuVdClass, RDCUCL_AC_CLAIMS_COMPANION(vs),
                        rhost, dev, iface, end, &host);
    if (rc != RDCUCL_OK) return rc;
    inst = RdcuClChInst(host);
    if (host_ops->fenced() || rdcu_cam_attach(&camera, inst, usbdev) != RDCU_E_OK) {
        RdcuClChDetach(&RdcuVdClass, dev);
        return RDCUCL_E_NOMEM;
    }
    i = cam_index(inst);
    cam_binding[i].vs = (UCHAR)vs;
    cam_binding[i].hc = (UCHAR)host_ops->hc(rhost);
    cam_binding[i].host = host;
    return RDCUCL_OK;
}

static void cam_leaving(RDCU_DEV *dev)
{
    unsigned i;
    for (i = 0; i < WINUSB_MAX_CAMS; ++i) {
        RDCUCL_HOST *host = cam_binding[i].host;
        if (host && (!dev || RdcuClChDev(host) == dev)) {
            cam_binding[i].host = NULL;
            rdcu_cam_detach(&camera, RdcuClChInst(host));
        }
    }
}

static const RDCUCL_CB_ROW cam_row = {
    RDCU_CAM_CLASS_NAME, 0x0E, 1, cam_attach, cam_leaving, NULL, NULL, NULL, TRUE
};

struct rdcu_cam_glue *rdcu_camh_register(const struct rdcu_camh_ops *ops,
                                         const struct rdcu_cam_plan_scratch *scratch,
                                         ULONG pool_kb, ULONG pool_max_kb)
{
    host_ops = ops;
    host_scratch = scratch;
    camera.ops = &cam_ops;
    camera.queues = ops->queues;
    camera.clock = ops->clock;
    camera.pool_kb = pool_kb;
    camera.pool_max_kb = pool_max_kb;
    return RdcuClCbRegister(&cam_row) == RDCUCL_OK ? &camera : NULL;
}

void rdcu_camh_gone(void)
{
    cam_leaving(NULL);
}

void rdcu_camh_close(void)
{
    unsigned i;

    if (camera.ops) rdcu_cam_service(&camera, 1);
    for (i = 0; i < WINUSB_MAX_CAMS; ++i) {
        RDCUCL_HOST *host = cam_binding[i].host;
        if (host) {
            RDCU_DEV *dev = RdcuClChDev(host);
            cam_binding[i].host = NULL;
            rdcu_cam_detach(&camera, RdcuClChInst(host));
            RdcuClChDetach(&RdcuVdClass, dev);
        }
    }
}

void rdcu_camh_service(int stopping)
{
    if (camera.ops) rdcu_cam_service(&camera, stopping);
    if (stopping) rdcu_camh_gone();
}
