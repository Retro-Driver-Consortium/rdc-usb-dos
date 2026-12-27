/*
 * dev-xfertest.c - a deterministic vendor class USB device for the generic
 *                  transfer readings of a DOS driver (rdc-usb-dos, design
 *                  record 0045, test plan).
 *
 *   usb-xfertest   vendor class, 46f4:00b6, one interface:
 *                    0x81 bulk IN   source: byte n of the stream since the
 *                                   last reset is (n * 13 + 7) & 255; each
 *                                   transfer gets min(asked, inlen) bytes
 *                                   (inlen 0: as many as asked), so a short
 *                                   read is a read with inlen below the ask
 *                    0x02 bulk OUT  sink: the stream must be the same
 *                                   pattern; a byte that differs is counted
 *                    0x83 interrupt IN, 8 bytes: a counter, every poll
 *                  Control (vendor requests, recipient device):
 *                    C0 01  statistics, 32 bytes, u32 little endian: IN bytes,
 *                           OUT bytes, OUT mismatches, IN transfers, OUT
 *                           transfers, control requests, interrupt polls,
 *                           flags (bit 0 IN halted, bit 1 OUT halted,
 *                           bit 2 INT halted)
 *                    40 02  inlen = wValue
 *                    40 03  the next wValue IN transfers of bulk 0x81 answer
 *                           NAK (65535: for ever, until reset or a new 03)
 *                    40 04  bulk IN 0x81 halts (STALL) after wValue more IN
 *                           transfers answered; CLEAR_FEATURE(ENDPOINT_HALT)
 *                           ends it
 *                    40 05  bulk OUT 0x02 halts after wValue more OUT
 *                           transfers; CLEAR_FEATURE ends it
 *                    40 06  the same for the interrupt IN 0x83
 *                    40 07  the interrupt IN 0x83 answers NAK for wValue
 *                           polls
 *                    40 08  everything back to the state after a reset
 *                    C0 20  wLength bytes, byte i = (i * 3 + wValue) & 255
 *                    40 21  up to 256 bytes stored
 *                    C0 22  the stored bytes, wLength of them (zero padded)
 *                    40 23  no data stage: counted only
 *  Full speed (64 byte packets) and high speed (512) descriptors.
 *
 * Like other QEMU devices that NAK, the fixture schedules usb_wakeup() after
 * a finite NAK or a request that can end a NAK or clear a halt. QEMU's xHCI
 * retries a NAKed TD only on a doorbell or wakeup. The other host controller
 * models poll on their own and are unaffected.
 * Only the endpoint concerned is woken, since a wakeup restarts a stopped
 * endpoint in QEMU's xHCI.
 *
 * Copyright (C) 2026 Retro Driver Consortium.  GPL-2.0-or-later.
 */
#include "qemu/osdep.h"
#include "qemu/module.h"
#include "qemu/timer.h"
#include "hw/core/qdev-properties.h"
#include "hw/usb/usb.h"
#include "desc.h"
#include "qom/object.h"

#define TYPE_USB_XFERTEST "usb-xfertest"
OBJECT_DECLARE_SIMPLE_TYPE(USBXferTestState, USB_XFERTEST)

struct USBXferTestState {
    USBDevice dev;
    QEMUTimer *wake;
    bool wake_in, wake_int;
    uint32_t inlen;
    uint32_t in_bytes, out_bytes, out_bad;
    uint32_t in_xfers, out_xfers, ctl_reqs, int_polls;
    uint32_t in_nak, int_nak;
    uint32_t in_halt_after, out_halt_after, int_halt_after;   /* 0: not armed; n: halts when n reaches 1 */
    bool in_halted, out_halted, int_halted;
    uint32_t tick;
    uint8_t store[256];
};

enum { STR_MANUFACTURER = 1, STR_PRODUCT, STR_SERIALNUMBER };

static const USBDescStrings desc_strings = {
    [STR_MANUFACTURER] = "QEMU",
    [STR_PRODUCT]      = "Transfer Test Device",
    [STR_SERIALNUMBER] = "XT0001",
};

#define XT_IFACE(mps)                                                           \
    {                                                                           \
        .bInterfaceNumber = 0,                                                  \
        .bNumEndpoints = 3,                                                     \
        .bInterfaceClass = USB_CLASS_VENDOR_SPEC,                               \
        .bInterfaceSubClass = 0xB6,                                             \
        .eps = (USBDescEndpoint[]) {                                            \
            { .bEndpointAddress = USB_DIR_IN | 1, .bmAttributes = USB_ENDPOINT_XFER_BULK, \
              .wMaxPacketSize = mps },                                          \
            { .bEndpointAddress = USB_DIR_OUT | 2, .bmAttributes = USB_ENDPOINT_XFER_BULK, \
              .wMaxPacketSize = mps },                                          \
            { .bEndpointAddress = USB_DIR_IN | 3, .bmAttributes = USB_ENDPOINT_XFER_INT, \
              .wMaxPacketSize = 8, .bInterval = 4 },                            \
        },                                                                      \
    }

static const USBDescIface iface_full = XT_IFACE(64);
static const USBDescIface iface_high = XT_IFACE(512);

#define XT_DEVICE(bcd, ifp)                                                     \
    {                                                                           \
        .bcdUSB = bcd, .bMaxPacketSize0 = 64, .bNumConfigurations = 1,          \
        .confs = (USBDescConfig[]) {                                            \
            { .bNumInterfaces = 1, .bConfigurationValue = 1,                    \
              .bmAttributes = USB_CFG_ATT_ONE | USB_CFG_ATT_SELFPOWER,          \
              .bMaxPower = 50, .nif = 1, .ifs = ifp },                          \
        },                                                                      \
    }

static const USBDescDevice dev_full = XT_DEVICE(0x0110, &iface_full);
static const USBDescDevice dev_high = XT_DEVICE(0x0200, &iface_high);

static const USBDesc desc = {
    .id = {
        .idVendor = 0x46f4, .idProduct = 0x00b6, .bcdDevice = 0x0100,
        .iManufacturer = STR_MANUFACTURER, .iProduct = STR_PRODUCT,
        .iSerialNumber = STR_SERIALNUMBER,
    },
    .full = &dev_full,
    .high = &dev_high,
    .str = desc_strings,
};

static void xt_wake(void *opaque)
{
    USBXferTestState *s = opaque;
    bool wake_in = s->wake_in;
    bool wake_int = s->wake_int;

    s->wake_in = s->wake_int = false;
    if (s->dev.attached) {
        if (wake_in) {
            usb_wakeup(usb_ep_get(&s->dev, USB_TOKEN_IN, 1), 0);
        }
        if (wake_int) {
            usb_wakeup(usb_ep_get(&s->dev, USB_TOKEN_IN, 3), 0);
        }
    }
}

static void xt_wake_soon(USBXferTestState *s, bool in, bool intr)
{
    s->wake_in |= in;
    s->wake_int |= intr;
    if (!timer_pending(s->wake)) {
        timer_mod_ns(s->wake, qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL) + SCALE_MS);
    }
}

static void xt_clear(USBXferTestState *s)
{
    s->in_bytes = s->out_bytes = s->out_bad = 0;
    s->in_xfers = s->out_xfers = s->ctl_reqs = s->int_polls = 0;
    s->in_nak = s->int_nak = 0;
    s->in_halt_after = s->out_halt_after = s->int_halt_after = 0;
    s->in_halted = s->out_halted = s->int_halted = false;
    s->tick = 0;
}

static void xt_handle_reset(USBDevice *dev)
{
    USBXferTestState *s = USB_XFERTEST(dev);

    timer_del(s->wake);
    s->wake_in = s->wake_int = false;
    xt_clear(s);
}

static void xt_handle_control(USBDevice *dev, USBPacket *p, int request, int value,
                              int index, int length, uint8_t *data)
{
    USBXferTestState *s = USB_XFERTEST(dev);
    int ret = usb_desc_handle_control(dev, p, request, value, index, length, data);
    int i;

    if (ret >= 0) {
        return;
    }
    s->ctl_reqs++;
    switch (request) {
    case (USB_DIR_IN | USB_TYPE_VENDOR | USB_RECIP_DEVICE) << 8 | 0x01: {
        uint32_t flags = (s->in_halted ? 1 : 0) | (s->out_halted ? 2 : 0) | (s->int_halted ? 4 : 0);
        uint8_t b[32];
        stl_le_p(b, s->in_bytes);
        stl_le_p(b + 4, s->out_bytes);
        stl_le_p(b + 8, s->out_bad);
        stl_le_p(b + 12, s->in_xfers);
        stl_le_p(b + 16, s->out_xfers);
        stl_le_p(b + 20, s->ctl_reqs);
        stl_le_p(b + 24, s->int_polls);
        stl_le_p(b + 28, flags);
        p->actual_length = MIN(length, 32);
        memcpy(data, b, p->actual_length);
        return;
    }
    case (USB_TYPE_VENDOR | USB_RECIP_DEVICE) << 8 | 0x02:
        s->inlen = value;
        return;
    case (USB_TYPE_VENDOR | USB_RECIP_DEVICE) << 8 | 0x03:
        s->in_nak = value;
        xt_wake_soon(s, true, false);
        return;
    case (USB_TYPE_VENDOR | USB_RECIP_DEVICE) << 8 | 0x04:
        s->in_halt_after = value ? value : 1;
        return;
    case (USB_TYPE_VENDOR | USB_RECIP_DEVICE) << 8 | 0x05:
        s->out_halt_after = value ? value : 1;
        return;
    case (USB_TYPE_VENDOR | USB_RECIP_DEVICE) << 8 | 0x06:
        s->int_halt_after = value ? value : 1;
        return;
    case (USB_TYPE_VENDOR | USB_RECIP_DEVICE) << 8 | 0x07:
        s->int_nak = value;
        xt_wake_soon(s, false, true);
        return;
    case (USB_TYPE_VENDOR | USB_RECIP_DEVICE) << 8 | 0x08:
        xt_clear(s);
        s->ctl_reqs = 1;
        xt_wake_soon(s, true, true);
        return;
    case (USB_DIR_IN | USB_TYPE_VENDOR | USB_RECIP_DEVICE) << 8 | 0x20:
        for (i = 0; i < length; i++) {
            data[i] = (uint8_t)(i * 3 + value);
        }
        p->actual_length = length;
        return;
    case (USB_TYPE_VENDOR | USB_RECIP_DEVICE) << 8 | 0x21:
        memset(s->store, 0, sizeof(s->store));
        memcpy(s->store, data, MIN(length, (int)sizeof(s->store)));
        return;
    case (USB_DIR_IN | USB_TYPE_VENDOR | USB_RECIP_DEVICE) << 8 | 0x22:
        for (i = 0; i < length; i++) {
            data[i] = i < (int)sizeof(s->store) ? s->store[i] : 0;
        }
        p->actual_length = length;
        return;
    case (USB_TYPE_VENDOR | USB_RECIP_DEVICE) << 8 | 0x23:
        return;
    /* CLEAR_FEATURE(ENDPOINT_HALT), as a real device answers it */
    case EndpointOutRequest | USB_REQ_CLEAR_FEATURE:
        if (value == 0) {
            if (index == 0x81) {
                s->in_halted = false;
                xt_wake_soon(s, true, false);
                return;
            }
            if (index == 0x02) {
                s->out_halted = false;
                return;
            }
            if (index == 0x83) {
                s->int_halted = false;
                xt_wake_soon(s, false, true);
                return;
            }
        }
        break;
    }
    p->status = USB_RET_STALL;
}

/* a halt armed with a count: the transfer that takes the count to its end
   is the last answered, the next one stalls */
static bool xt_count_halt(uint32_t *after, bool *halted)
{
    if (*after && --*after == 0) {
        *halted = true;
        return true;
    }
    return false;
}

static void xt_handle_data(USBDevice *dev, USBPacket *p)
{
    USBXferTestState *s = USB_XFERTEST(dev);
    uint8_t b[512];

    switch (p->pid) {
    case USB_TOKEN_IN:
        if (p->ep->nr == 1) {
            size_t n = p->iov.size, k, i;
            if (s->in_halted) {
                p->status = USB_RET_STALL;
                return;
            }
            if (s->in_nak) {
                if (s->in_nak != 65535) {
                    s->in_nak--;
                    xt_wake_soon(s, true, false);
                }
                p->status = USB_RET_NAK;
                return;
            }
            if (s->inlen && s->inlen < n) {
                n = s->inlen;
            }
            while (n) {
                k = MIN(n, sizeof(b));
                for (i = 0; i < k; i++) {
                    b[i] = (uint8_t)((s->in_bytes + p->actual_length + i) * 13 + 7);
                }
                usb_packet_copy(p, b, k);
                n -= k;
            }
            s->in_bytes += p->actual_length;
            s->in_xfers++;
            xt_count_halt(&s->in_halt_after, &s->in_halted);
        } else if (p->ep->nr == 3) {
            if (s->int_halted) {
                p->status = USB_RET_STALL;
                return;
            }
            if (s->int_nak) {
                s->int_nak--;
                xt_wake_soon(s, false, true);
                p->status = USB_RET_NAK;
                return;
            }
            memset(b, 0, 8);
            stl_le_p(b, ++s->tick);
            usb_packet_copy(p, b, MIN(8, p->iov.size));
            s->int_polls++;
            xt_count_halt(&s->int_halt_after, &s->int_halted);
        } else {
            p->status = USB_RET_STALL;
        }
        break;
    case USB_TOKEN_OUT:
        if (p->ep->nr == 2) {
            size_t n = p->iov.size, k, i;
            if (s->out_halted) {
                p->status = USB_RET_STALL;
                return;
            }
            while (n) {
                k = MIN(n, sizeof(b));
                usb_packet_copy(p, b, k);
                for (i = 0; i < k; i++) {
                    if (b[i] != (uint8_t)((s->out_bytes + p->actual_length - k + i) * 13 + 7)) {
                        s->out_bad++;
                    }
                }
                n -= k;
            }
            s->out_bytes += p->actual_length;
            s->out_xfers++;
            xt_count_halt(&s->out_halt_after, &s->out_halted);
        } else {
            p->status = USB_RET_STALL;
        }
        break;
    default:
        p->status = USB_RET_STALL;
        break;
    }
}

static void xt_realize(USBDevice *dev, Error **errp)
{
    USBXferTestState *s = USB_XFERTEST(dev);

    usb_desc_create_serial(dev);
    usb_desc_init(dev);
    s->wake = timer_new_ns(QEMU_CLOCK_VIRTUAL, xt_wake, s);
}

static void xt_unrealize(USBDevice *dev)
{
    USBXferTestState *s = USB_XFERTEST(dev);

    timer_del(s->wake);
    timer_free(s->wake);
}

static const Property xt_properties[] = {
    DEFINE_PROP_UINT32("inlen", USBXferTestState, inlen, 0),
};

static void xt_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);
    USBDeviceClass *uc = USB_DEVICE_CLASS(klass);

    uc->realize = xt_realize;
    uc->unrealize = xt_unrealize;
    uc->product_desc = desc_strings[STR_PRODUCT];
    uc->usb_desc = &desc;
    uc->handle_attach = usb_desc_attach;
    uc->handle_reset = xt_handle_reset;
    uc->handle_control = xt_handle_control;
    uc->handle_data = xt_handle_data;
    device_class_set_props(dc, xt_properties);
    set_bit(DEVICE_CATEGORY_MISC, dc->categories);
}

static const TypeInfo xt_info = {
    .name = TYPE_USB_XFERTEST,
    .parent = TYPE_USB_DEVICE,
    .instance_size = sizeof(USBXferTestState),
    .class_init = xt_class_init,
};

static void xt_register_types(void)
{
    type_register_static(&xt_info);
}

type_init(xt_register_types)
