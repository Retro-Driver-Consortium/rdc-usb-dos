/* The camera's class binding, one for both hosts that serve cameras: the DOS
 * image and the Windows 3.x enhanced mode driver's camera part (design record
 * 0036). What differs between them is in struct rdcu_camh_ops. */
#ifndef RDCUCAMH_H
#define RDCUCAMH_H

#include "rdcuclac.h"
/* rdcuhost.h's codes of these names are the controller cores'; the camera glue
   answers the programming interface's (question 901). */
#ifndef RDCUAPI_H
#undef RDCU_E_IO
#undef RDCU_E_BUSY
#endif
#include "rdcucamg.h"
#include "rdcucamp.h"

struct rdcu_camh_ops {
    ULONG (*clock)(void);                   /* milliseconds */
    int (*on_work)(void);                   /* nonzero: on the worker's stack */
    int (*fenced)(void);                    /* nonzero: no new camera is taken */
    ULONG (*queue_ms)(void);                /* the cores' isochronous queue setting */
    /* the node's id in the USB tree, 0: the device is not to be taken */
    USHORT (*usbdev)(const RDCU_HOST *host, const RDCU_DEV *dev);
    int (*hc)(RDCU_HOST *host);             /* RDCU_CAM_HC_* */
    unsigned (*pool_runs)(int, void *, unsigned,
                          void (*)(void *, unsigned, ULONG, ULONG));
    unsigned (*pool_entries)(void);
    void (*log)(int reason, ULONG value, ULONG granted_ms);
    const struct rdcu_cam_queues *queues;   /* NULL: DOS's one time ahead */
};

/* Registers the class row; before the first device is bound. 0: refused.
 * scratch and ops stay the caller's and are kept. */
struct rdcu_cam_glue *rdcu_camh_register(const struct rdcu_camh_ops *ops,
                                         const struct rdcu_cam_plan_scratch *scratch,
                                         ULONG pool_kb, ULONG pool_max_kb);
/* Stops the streams and detaches every camera, the video core with it: for a
 * host that takes back the core's memory while the controllers run. */
void rdcu_camh_close(void);
/* Withdraws every camera. */
void rdcu_camh_gone(void);
/* A worker pass; stopping: streams are stopped and the cameras detached. */
void rdcu_camh_service(int stopping);
/* A control request to the video core under the binding's hold. */
RDCUCL_STATUS rdcu_camh_control(RDCUCL_INST *inst, WINUSB_VID_CONTROL *ctl);

#endif
