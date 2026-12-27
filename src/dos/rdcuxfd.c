/* rdcuxfd.c - DOS host adapter for record 0045's generic transfers. */
#include "rdcuhost.h"
#include "rdcucpu.h"
#include "rdcutest.h"
#include "rdcuhcc.h"
#include "rdcuxfer.h"

#if RDCU_API_V09
enum { CORE_BUSY = RDCU_E_BUSY };
#undef RDCU_E_BUSY
#undef RDCU_E_IO
#include "rdcuapi.h"

struct dos_xfer {
    RDCU_XFER x;
    RDCU_DEVADDR pages[RDCU_USB_DATA_MAX / 4096UL];
};

RDCU_C_ASSERT(XfdOverhead, sizeof(struct dos_xfer) <= RDCU_XFER_OVERHEAD - 64);
static struct dos_xfer xfd[RDCU_XFER_SLOTS];
static const RDCU_XFER empty_xfer;

static struct rdcu_hcc_dev *slot_of(u32 id, u32 generation)
{
    struct rdcu_hcc_dev *s;

    if (!id || id > RDCU_HCC_DEVS) return NULL;
    s = &rdcu_hcc_devs[id - 1];
    return s->dev != NULL && s->xfer_gen == generation ? s : NULL;
}

static int xfd_config(u32 id, u32 generation, struct rdcu_xfer_config *c)
{
    struct rdcu_hcc_dev *s = slot_of(id, generation);
    RDCU_DEV_INFO info;
    if (s == NULL || RdcuDevInfo(s->dev, &info) != RDCU_OK) return 0;
    c->data = info.Config;
    c->length = (u32)info.ConfigLength;
    c->domain = s->host;
    c->sg_max = info.SgMax;
    c->configurations = info.Device[17];
    c->qualifier = (unsigned char)(info.Device[3] >= 2 &&
                   info.Speed >= RDCU_SPEED_FULL && info.Speed <= RDCU_SPEED_HIGH);
    c->other_configurations = &s->xfer_other_configs;
    c->limited_bulk = (unsigned char)(s->host->type == HCC_UHCI || s->host->type == HCC_OHCI);
    c->queue_ok = (unsigned char)info.QueueOk;
    return 1;
}

static unsigned short reply(RDCU_STATUS status)
{
    switch (status) {
    case RDCU_OK: return RDCU_E_OK;
    case CORE_BUSY: return RDCU_E_BUSY;
    case RDCU_E_STALL: return RDCU_E_USBSTALL;
    case RDCU_E_TIMEOUT: return RDCU_E_XFERTIMEOUT;
    case RDCU_E_CANCELLED: return RDCU_E_XFERCANCEL;
    case RDCU_E_REFUSED: return RDCU_E_XFERCANCEL;
    case RDCU_E_GONE: return RDCU_E_NODEV;
    case RDCU_E_PARAM: return RDCU_E_BADARG;
    case RDCU_E_NOT_SUPPLIED: return RDCU_E_UNSUPPORTED;
    default: return RDCU_E_IO;
    }
}

static int work_held(const struct RdcuHost *h)
{
    return h->in_work || h->work_last == RDCU_WORK_PARKED || h->stage_depth;
}

/* Nominal bytes per frame at low/full speed or service microframe at
   high/SuperSpeed. The core still accounts for framing, TT and class traffic.
   USB 2.0 sections 5.7.3 and 9.6.6, USB 3.2 sections 9.6.6 and 9.6.7. */
static int periodic_room(const unsigned char *ep, u32 speed, const unsigned char *end)
{
    u32 packet = ep[4] | ((u32)ep[5] << 8);
    u32 bytes = packet & 0x7FF, interval = ep[6], budget;

    if (!bytes || !interval) return 0;
    if (speed <= RDCU_SPEED_FULL) {
        budget = speed == RDCU_SPEED_LOW ? 187 : 1500;
    } else {
        if (interval > 16) return 0;
        interval = 1UL << (interval - 1);
        if (speed == RDCU_SPEED_HIGH) {
            u32 mult = (packet >> 11) & 3;
            if (mult == 3) return 0;
            bytes *= mult + 1;
            budget = 7500;
        } else {
            const unsigned char *companion = ep + ep[0];
            u32 advertised;
            if (end - companion < 6 || companion[0] < 6 ||
                companion[0] > end - companion || companion[1] != 0x30 ||
                companion[2] > 15) return 0;
            bytes *= (u32)companion[2] + 1;
            advertised = companion[4] | ((u32)companion[5] << 8);
            if (bytes < advertised) bytes = advertised;
            budget = 62500;             /* use 5 Gb/s even for SuperSpeedPlus */
        }
    }
    return bytes * 8 <= budget * interval;
}

static unsigned short xfd_open(u32 id, u32 generation, const unsigned char *ep, void **out)
{
    const struct rdcu_hcc_dev *s = slot_of(id, generation);
    RDCU_PIPE *pipe = NULL;
    RDCU_DEV_INFO info;
    RDCU_STATUS status;

    if (s == NULL) return RDCU_E_NODEV;
    if (ep == NULL) {
        pipe = RdcuDevPipe0(s->dev);
        status = pipe != NULL ? RDCU_OK : RDCU_E_GONE;
    } else {
        if (work_held(s->host)) return RDCU_E_BUSY;
        if ((ep[3] & 3) == 3) {
            if (RdcuDevInfo(s->dev, &info) != RDCU_OK) return RDCU_E_NODEV;
            if (!periodic_room(ep, info.Speed, info.Config + info.ConfigLength))
                return RDCU_XFER_NOBW;
        }
        /* The SuperSpeed companion follows ep within the core's Config. */
        status = RdcuPipeOpen(s->dev, ep, &pipe);
    }
    *out = pipe;
    return status == RDCU_E_NOBW ? RDCU_XFER_NOBW : reply(status);
}

static unsigned short xfd_reset(void *pipe, const void *domain)
{
    if (work_held(domain)) return RDCU_E_BUSY;
    return reply(RdcuPipeReset(pipe));
}

static int xfd_close(void *pipe, const void *domain)
{
    RDCU_STATUS status;

    if (work_held(domain)) return 0;
    status = RdcuPipeClose(pipe);
    return status == RDCU_OK || status == RDCU_E_KEPT;
}

static void xfd_done(RDCU_XFER *x)
{
    struct dos_xfer *d = x->Context;
    rdcu_xfer_complete((unsigned)(d - xfd), reply(x->Status), (u32)x->Actual, 0);
}

int rdcu_xfd_kept(RDCU_XFER *x)
{
    unsigned i;
    if (x == NULL || x->Context == NULL) return 0;
    for (i = 0; i < RDCU_XFER_SLOTS; i++) {
        if (x->Context != &xfd[i]) continue;
        rdcu_xfer_complete(i, RDCU_E_IO, 0, 1);
        return 1;
    }
    return 0;
}

static unsigned short xfd_submit(void *pipe, unsigned slot, const void *domain,
                                  void *data, u32 dma, u32 length, u32 sg_max, int in,
                                  const unsigned char *setup)
{
    struct dos_xfer *d = &xfd[slot];
    const struct RdcuHost *host = domain;
    RDCU_XFER *x = &d->x;
    unsigned i;
    RDCU_STATUS status;

    *x = empty_xfer;
    x->Context = d;
    x->Complete = xfd_done;
    x->Pipe = pipe;
    x->Buffer = data;
    x->DevAddr = length ? dma : 0;
    x->Length = length;
    x->Direction = in ? RDCU_DIR_IN : RDCU_DIR_OUT;
    x->Flags = in ? RDCU_XFER_SHORT_OK : 0;
    if (setup != NULL)
        for (i = 0; i < sizeof(x->Setup); i++) x->Setup[i] = setup[i];
    /* Give capable paths a page list so the core reports individual
       retention. Legacy contiguous fallback is covered by DmaKeep. */
    if (length && length <= sg_max &&
        (host->type == HCC_XHCI || (host->type == HCC_EHCI && setup == NULL))) {
        x->Pages = d->pages;
        x->PageCount = (length + 4095UL) / 4096UL;
        for (i = 0; i < x->PageCount; i++) d->pages[i] = dma + i * 4096UL;
    }
    status = RdcuXferSubmit(pipe, x);
    return reply(status);
}

static int xfd_cancel_one(void *pipe, unsigned slot)
{
    return RdcuXferCancelOne(pipe, &xfd[slot].x) != RDCU_FALSE;
}

static void xfd_cancel_pipe(void *pipe)
{
    (void)RdcuXferCancelRequest(pipe);
}

static const struct rdcu_xfer_io xfd_ops = {
    xfd_config, xfd_open, xfd_reset, xfd_close, xfd_submit, xfd_cancel_one, xfd_cancel_pipe
};

void rdcu_xfd_init(u32 linear, u32 physical, u32 size)
{
    if (size < 128UL * 1024 || size > 256UL * 1024 ||
        (physical & 4095) || physical + size < physical) size = 0;
    rdcu_xfer_pool(&xfd_ops, size ? (void *)linear : NULL, physical, size);
}
#endif
