/* rdcuvbtg.c - the bridge of rdcuvbt.c bound to the enhanced mode driver
   (design record 0054, sections 3, 4 and 6): the class rows that keep a
   Bluetooth controller, the transfers over rdc-usb-core's host contract and
   the DMA pool, and the input host. Built with RDCU_WIN386_BT alone.

   Copyright (c) 2026 Retro Driver Consortium. */
#include "rdcuvsvc.h"
#include "rdcuclcb.h"
#include "rdcuvinp.h"
#include "rdcuhdsg.h"
#include "rdcukey.h"
#include "rdcvtime.h"
#include "rdcvcpu.h"
#include "rdcuvbt.h"

/* The keyboard's source among the key translator's: the HID instances take
   theirs from 0 up. */
#define BT_KEY_SOURCE (RDCU_KEY_SOURCES - 1)
#define BT_INTERRUPTS 0x200UL

static RDCV_EVENT event;
static int event_ready;

/* In a transfer's room: the RDCU_XFER, then its page list (at most 3 entries
   for RDBT_BIG bytes not starting on a page). */
#define ROOM_PAGES 32
typedef char transfer_room[sizeof(RDCU_XFER) <= ROOM_PAGES * sizeof(unsigned long) &&
                           (ROOM_PAGES + 3) * sizeof(unsigned long) <= sizeof(((struct rdbt_xf *)0)->room) ? 1 : -1];

static int status_of(RDCU_STATUS s)
{
    switch (s) {
    case RDCU_OK:          return RDBT_OK;
    case RDCU_E_STALL:     return RDBT_STALL;
    case RDCU_E_TIMEOUT:   return RDBT_TIMEOUT;
    case RDCU_E_CANCELLED: return RDBT_CANCEL;
    case RDCU_E_GONE:      return RDBT_GONE;
    case RDCU_E_BABBLE:    return RDBT_BABBLE;
    case RDCU_E_NOMEM:     return RDBT_NOMEM;
    case RDCU_E_PARAM:     return RDBT_BADPARAM;
    default:               return RDBT_ERROR;
    }
}

static int bt_info(void *dev, struct rdbt_info *out)
{
    RDCU_DEV_INFO di;
    unsigned i;

    if (RdcuDevInfo(dev, &di) != RDCU_OK)
        return 0;
    for (i = 0; i < sizeof(out->device); ++i)
        out->device[i] = di.Device[i];
    out->config = di.Config;
    out->config_len = di.ConfigLength;
    out->speed = (unsigned char)di.Speed;   /* RDCU_SPEED_* are the client's numbers */
    out->port = (unsigned char)di.Port;
    return 1;
}

static void *bt_buffers(void *dev, unsigned long bytes, unsigned long *phys)
{
    u32 at = 0;
    /* out of the computer's own share of the block, not a dock's */
    void *p = rdcu_run_dma((u32)bytes, 4096, 0, &at, 0);

    (void)dev;
    *phys = at;
    return p;
}

/* The core takes only a pointer into its own copy of the configuration. */
static int bt_pipe_open(void *dev, unsigned long offset, void **pipe)
{
    RDCU_PIPE *p = RDCU_NULL;
    RDCU_DEV_INFO di;
    int st;

    if (RdcuDevInfo(dev, &di) != RDCU_OK)
        return RDBT_GONE;
    if (!di.Config || offset + 7 > di.ConfigLength)
        return RDBT_BADPARAM;
    st = status_of(RdcuPipeOpen(dev, di.Config + offset, &p));
    *pipe = p;
    return st;
}

/* A kept transfer is told by itself (RdcuSvcXferKept). */
static int bt_pipe_close(void *pipe)
{
    RDCU_STATUS s = RdcuPipeClose(pipe);

    return s == RDCU_OK || s == RDCU_E_KEPT ? RDBT_OK : status_of(s);
}
static int bt_pipe_reset(void *pipe) { return status_of(RdcuPipeReset(pipe)); }

static void bt_done(RDCU_XFER *xfer)
{
    rdbt_completed(xfer->Context, status_of(xfer->Status), (unsigned long)xfer->Actual);
    rdcv_event_set(&event);
}

static int bt_submit(void *dev, void *pipe, struct rdbt_xf *x)
{
    RDCU_XFER *t = (RDCU_XFER *)x->room;
    unsigned char *clear = (unsigned char *)t;
    RDCU_PIPE *p = pipe ? (RDCU_PIPE *)pipe : RdcuDevPipe0(dev);
    RDCU_STATUS s;
    RDCU_DEV_INFO di;
    unsigned i;

    if (!p)
        return RDBT_GONE;
    for (i = 0; i < sizeof(*t); ++i)
        clear[i] = 0;
    t->Pipe = p;
    t->Buffer = x->len ? x->buf : RDCU_NULL;
    /* A page list where the core takes one: after an unproven halt the core then
       holds the transfer and tells it kept, where a contiguous buffer would be
       ended and used again. */
    if (x->len && RdcuDevInfo(dev, &di) == RDCU_OK && di.SgMax >= x->len) {
        RDCU_DEVADDR *pages = (RDCU_DEVADDR *)(x->room + ROOM_PAGES);
        RDCU_U32 first = (RDCU_U32)x->phys & ~(RDCU_PAGE_SIZE - 1);

        t->PageOffset = (RDCU_U32)x->phys - first;
        t->PageCount = (t->PageOffset + (RDCU_U32)x->len + RDCU_PAGE_SIZE - 1) / RDCU_PAGE_SIZE;
        for (i = 0; i < t->PageCount; ++i)
            pages[i] = first + i * RDCU_PAGE_SIZE;
        t->Pages = pages;
    } else
        t->DevAddr = x->len ? (RDCU_DEVADDR)x->phys : 0;
    t->Length = (RDCU_SIZE)x->len;
    t->Direction = x->in ? RDCU_DIR_IN : RDCU_DIR_OUT;
    t->Flags = x->in ? RDCU_XFER_SHORT_OK : 0;
    t->Complete = bt_done;
    t->Context = x;
    for (i = 0; i < 8; ++i)
        t->Setup[i] = x->setup[i];
    s = RdcuXferSubmit(p, t);
    if (s == RDCU_OK)
        return RDBT_PENDING;
    return s == RDCU_E_BUSY ? RDBT_TIMEOUT : status_of(s);
}

static void bt_cancel(void *dev, void *pipe, struct rdbt_xf *x)
{
    RDCU_PIPE *p = pipe ? (RDCU_PIPE *)pipe : RdcuDevPipe0(dev);

    if (p)
        (void)RdcuXferCancelOne(p, (RDCU_XFER *)x->room);
}

static int bt_stopping(void) { return rdcu_stop_pending() || rdcu_stop_terminal(); }

static int bt_may_wait(void)
{
    return rdcv_on_work_stack() && (cpu_flags() & BT_INTERRUPTS) && !bt_stopping();
}

/* In short pieces, so that a stop asked for meanwhile is not held up. */
static void bt_wait(const volatile int *done, unsigned long ms)
{
    unsigned long began = rdcv_ms();

    while (!*done && !bt_stopping() && rdcv_ms() - began < ms)
        (void)rdcu_exec_wait(&event, 1, 1, RDCU_NULL);
}

/* The executor is there once a class row has run; before it, and where the
   driver declined the hand-over, there is nothing to wake. */
static void bt_wake(void)
{
    if (event_ready)
        rdcu_exec_wake(0);
}

void rdbt_xfer_kept(const RDCU_XFER *xfer) { rdbt_kept(xfer->Context); }
static unsigned long bt_lock(void) { return rdcv_lock(); }
static void bt_unlock(unsigned long token) { rdcv_unlock((u32)token); }
static unsigned long bt_ms(void) { return rdcv_ms(); }

static void bt_key(unsigned keyboard, unsigned char usage, int up)
{
    rdcu_key_event(BT_KEY_SOURCE - keyboard, usage, up);
}

static void bt_mouse(unsigned down, unsigned up, int x, int y, int wheel)
{
    static const unsigned short downs[3] = { UMOU_LEFT_DOWN, UMOU_RIGHT_DOWN, UMOU_MIDDLE_DOWN };
    static const unsigned short ups[3] = { UMOU_LEFT_UP, UMOU_RIGHT_UP, UMOU_MIDDLE_UP };
    USB_MOUSE_EVENT e = {0};
    unsigned i;

    for (i = 0; i < 3; ++i) {
        if (down & (1U << i))
            e.ButtonFlags |= downs[i];
        if (up & (1U << i))
            e.ButtonFlags |= ups[i];
    }
    if (wheel) {
        e.ButtonFlags |= UMOU_WHEEL;
        e.Wheel = (SHORT)wheel;
    }
    e.X = x;
    e.Y = y;
    OsMouseInput(&e);
}

/* The lock lights the input host last read from Windows. */
static unsigned long bt_leds(void)
{
    int leds = rdcu_win386_input.last_leds;

    return leds < 0 ? 0 : (unsigned long)leds;
}

static void bt_log(const char *line) { rdcv_log(line); }

const struct rdbt_ops rdbt_host = {
    bt_info, bt_buffers, bt_pipe_open, bt_pipe_close, bt_pipe_reset,
    bt_submit, bt_cancel, bt_may_wait, bt_wait, bt_wake, bt_lock, bt_unlock, bt_ms,
    bt_key, bt_mouse, bt_leds, bt_log, bt_stopping
};

/* The interface is offered to the bridge; taken when it is one of a kept
   controller's Bluetooth interfaces. */
static RDCUCL_STATUS bt_attach(RDCU_HOST *host, RDCU_DEV *dev,
                               const UCHAR *iface, const UCHAR *end)
{
    RDCU_DEV_INFO di;
    unsigned short vid, pid;

    (void)host;
    (void)end;
    if (!event_ready) {
        rdcv_event_init(&event);
        event_ready = 1;
    }
    if (RdcuDevInfo(dev, &di) != RDCU_OK)
        return RDCUCL_CB_DECLINED;
    vid = (unsigned short)(di.Device[8] | (di.Device[9] << 8));
    pid = (unsigned short)(di.Device[10] | (di.Device[11] << 8));
#ifdef RDCU_BT_TEST_ANY
    (void)iface;
    if (!rdbt_offer(dev))
#else
    if (!(rdbt_hci_if(vid, pid, iface) || (iface[5] == 0xE0 && iface[6] == 1 && iface[7] == 1)) ||
        !rdbt_offer(dev))
#endif
        return RDCUCL_CB_DECLINED;
    return RDCUCL_OK;
}

/* Both rows tell of a departure; the second time there is nothing left. */
static void bt_leaving(RDCU_DEV *dev) { rdbt_leaving(dev); }

static const RDCUCL_CB_ROW bt_row = {
    "bluetooth", 0xE0, 1, bt_attach, bt_leaving, NULL, rdbt_service, rdbt_tick, FALSE
};
/* The makers whose controllers report a class of their own. */
static const RDCUCL_CB_ROW bt_vendor_row = {
    "bluetooth vendor", 0xFF, RDCUCL_CB_ANY, bt_attach, bt_leaving, NULL, NULL, NULL, FALSE
};

int rdbt_bind_classes(void)
{
    return RdcuClCbRegister(&bt_row) == RDCUCL_OK &&
           RdcuClCbRegister(&bt_vendor_row) == RDCUCL_OK;
}
