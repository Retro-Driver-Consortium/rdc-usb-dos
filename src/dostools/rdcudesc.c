/*
 * rdcudesc.c - a USB device's descriptors decoded field by field, with their bytes,
 * and the bounded text they are written into, for the DOS tool's /D (design record
 * 0012, section 2.2, question 186 (b)). From rdc-usb-windows' src/tree/rdcu_tr_core.c
 * (commit 40662f9), which is xHCI98 3.6.0.0's xhcitr/tr_core.c (commit 044021d), its
 * lines placed by scripts/arrival/tree-ranges.json, with record 0012's edits D1 (the
 * text streamed to a sink, never cut where one is set) and D2 (no trailing bytes of a
 * configuration or a BOS left unlisted). No operating system call; C89.
 */

#include <stdarg.h>
#include <string.h>
#include "rdcudesc.h"

void tr_text_init(TR_TEXT *t, char *buf, size_t cap)
{
    t->Buf = buf;
    t->Cap = cap;
    t->Len = 0;
    t->Overflow = 0;
    t->Sink = NULL;
    t->SinkCtx = NULL;
    if (cap > 0) {
        buf[0] = '\0';
    }
}

/* Record 0012, D1: the text so far handed to the sink, up to its last line break
 * where it has one, and the rest moved to the buffer's start; 0 where nothing could
 * be handed on (no sink, or nothing held). */
static int tr_drain(TR_TEXT *t)
{
    size_t k;

    if (t->Sink == NULL || t->Len == 0) {
        return 0;
    }
    for (k = t->Len; k > 0 && t->Buf[k - 1] != '\n'; k--) {
    }
    if (k == 0) {
        k = t->Len;
    }
    t->Sink(t->SinkCtx, t->Buf, k);
    memmove(t->Buf, t->Buf + k, t->Len - k);
    t->Len -= k;
    t->Buf[t->Len] = '\0';
    return 1;
}

void tr_text_flush(TR_TEXT *t)
{
    if (t->Sink != NULL && t->Len > 0) {
        t->Sink(t->SinkCtx, t->Buf, t->Len);
        t->Len = 0;
        t->Buf[0] = '\0';
    }
}

static void tr_ch(TR_TEXT *t, char c)
{
    if (t->Cap == 0) {
        t->Overflow = 1;
        return;
    }
    /* A line end already CR LF (a text written by this module, carried
     * again, as an elevated run's answer is) keeps its one CR. */
    if (c == '\n' && !(t->Len > 0 && t->Buf[t->Len - 1] == '\r')) {
        while (t->Len + 2 >= t->Cap) {
            if (!tr_drain(t)) {
                t->Overflow = 1;
                return;
            }
        }
        t->Buf[t->Len++] = '\r';
    } else {
        while (t->Len + 1 >= t->Cap) {
            if (!tr_drain(t)) {
                t->Overflow = 1;
                return;
            }
        }
    }
    t->Buf[t->Len++] = c;
    t->Buf[t->Len] = '\0';
}

void tr_text_mark_cut(TR_TEXT *t)
{
    size_t n = sizeof(TR_CUT_MARK) - 1;
    size_t keep;
    size_t k;

    if (!t->Overflow || t->Cap < n + 1) {
        return;
    }
    keep = t->Len;
    if (keep > t->Cap - n - 1) {
        keep = t->Cap - n - 1;
    }
    /* Back to the last line break within 256 bytes, so no line is cut in
     * two; else at keep, but never between a CR and its LF. */
    for (k = keep; k > 0 && keep - k < 256; k--) {
        if (t->Buf[k - 1] == '\n') {
            keep = k;
            break;
        }
    }
    if (keep > 0 && t->Buf[keep - 1] == '\r') {
        keep--;
    }
    if (keep >= 2 && t->Buf[keep - 1] == '\n' && t->Buf[keep - 2] == '\r') {
        keep -= 2;
    }
    memcpy(t->Buf + keep, TR_CUT_MARK, n + 1);
    t->Len = keep + n;
}

void tr_put(TR_TEXT *t, const char *s)
{
    while (*s != '\0') {
        tr_ch(t, *s++);
    }
}

static void tr_num(TR_TEXT *t, unsigned long v, int neg, unsigned int base,
                   int upper, int width, int zero, int left)
{
    char digits[24];
    int n = 0;
    int len;
    const char *set = upper ? "0123456789ABCDEF" : "0123456789abcdef";

    do {
        digits[n++] = set[v % base];
        v /= base;
    } while (v != 0 && n < (int)sizeof(digits));
    len = n + (neg ? 1 : 0);
    if (!left && !zero) {
        while (width > len) {
            tr_ch(t, ' ');
            width--;
        }
    }
    if (neg) {
        tr_ch(t, '-');
    }
    if (!left && zero) {
        while (width > len) {
            tr_ch(t, '0');
            width--;
        }
    }
    while (n > 0) {
        tr_ch(t, digits[--n]);
    }
    if (left) {
        while (width > len) {
            tr_ch(t, ' ');
            width--;
        }
    }
}

static void tr_vprintf(TR_TEXT *t, const char *fmt, va_list ap)
{
    while (*fmt != '\0') {
        int left = 0;
        int zero = 0;
        int width = 0;
        int isLong = 0;

        if (*fmt != '%') {
            tr_ch(t, *fmt++);
            continue;
        }
        fmt++;
        if (*fmt == '-') {
            left = 1;
            fmt++;
        }
        if (*fmt == '0') {
            zero = 1;
            fmt++;
        }
        while (*fmt >= '0' && *fmt <= '9') {
            width = width * 10 + (*fmt - '0');
            fmt++;
        }
        if (*fmt == 'l') {
            isLong = 1;
            fmt++;
        }
        switch (*fmt) {
        case 's': {
            const char *s = va_arg(ap, const char *);
            int len;
            if (s == NULL) {
                s = "(null)";
            }
            len = (int)strlen(s);
            if (!left) {
                while (width > len) {
                    tr_ch(t, ' ');
                    width--;
                }
            }
            tr_put(t, s);
            while (left && width > len) {
                tr_ch(t, ' ');
                width--;
            }
            break;
        }
        case 'c':
            tr_ch(t, (char)va_arg(ap, int));
            break;
        case 'd': {
            long v = isLong ? va_arg(ap, long) : (long)va_arg(ap, int);
            if (v < 0) {
                tr_num(t, (unsigned long)(-(v + 1)) + 1UL, 1, 10, 0, width,
                       zero, left);
            } else {
                tr_num(t, (unsigned long)v, 0, 10, 0, width, zero, left);
            }
            break;
        }
        case 'u':
        case 'x':
        case 'X': {
            unsigned long v = isLong ? va_arg(ap, unsigned long)
                                     : (unsigned long)va_arg(ap, unsigned int);
            tr_num(t, v, 0, *fmt == 'u' ? 10U : 16U, *fmt == 'X', width, zero,
                   left);
            break;
        }
        case '%':
            tr_ch(t, '%');
            break;
        case '\0':
            return;
        default:
            tr_ch(t, '%');
            tr_ch(t, *fmt);
            break;
        }
        fmt++;
    }
}

void tr_printf(TR_TEXT *t, const char *fmt, ...)
{
    va_list ap;

    va_start(ap, fmt);
    tr_vprintf(t, fmt, ap);
    va_end(ap);
}

void tr_hex(TR_TEXT *t, const unsigned char *b, size_t n, int indent)
{
    size_t i;
    int k;

    for (i = 0; i < n; i += 16) {
        size_t j;
        for (k = 0; k < indent; k++) {
            tr_ch(t, ' ');
        }
        tr_printf(t, "%04x:", (unsigned int)i);
        for (j = i; j < n && j < i + 16; j++) {
            tr_printf(t, " %02X", (unsigned int)b[j]);
        }
        tr_ch(t, '\n');
    }
}

static unsigned int tr_w16(const unsigned char *b)
{
    return (unsigned int)b[0] | ((unsigned int)b[1] << 8);
}

static TR_U32 tr_d32(const unsigned char *b)
{
    return (TR_U32)b[0] | ((TR_U32)b[1] << 8) | ((TR_U32)b[2] << 16) |
           ((TR_U32)b[3] << 24);
}

const char *tr_class_name(unsigned int cls)
{
    switch (cls) {
    case 0x00:
        return "defined per interface";
    case 0x01:
        return "Audio";
    case 0x02:
        return "Communications";
    case 0x03:
        return "Human Interface Device";
    case 0x05:
        return "Physical";
    case 0x06:
        return "Image";
    case 0x07:
        return "Printer";
    case 0x08:
        return "Mass Storage";
    case 0x09:
        return "Hub";
    case 0x0A:
        return "CDC Data";
    case 0x0B:
        return "Smart Card";
    case 0x0D:
        return "Content Security";
    case 0x0E:
        return "Video";
    case 0x0F:
        return "Personal Healthcare";
    case 0x10:
        return "Audio/Video";
    case 0x11:
        return "Billboard";
    case 0x12:
        return "Type-C Bridge";
    case 0xDC:
        return "Diagnostic";
    case 0xE0:
        return "Wireless Controller";
    case 0xEF:
        return "Miscellaneous";
    case 0xFE:
        return "Application Specific";
    case 0xFF:
        return "Vendor Specific";
    default:
        return "class not known";
    }
}

static void tr_bcd(TR_TEXT *t, const char *what, unsigned int v)
{
    tr_printf(t, "  %-20s %x.%02x\n", what, (v >> 8) & 0xFFU, v & 0xFFU);
}

void tr_dec_device(TR_TEXT *t, const unsigned char *d, size_t n)
{
    tr_put(t, "Device descriptor\n");
    if (n < 18 || d[0] < 18 || d[0] > n || d[1] != 0x01) {
        tr_put(t, "  (short or not a device descriptor)\n");
        tr_hex(t, d, n, 2);
        return;
    }
    tr_bcd(t, "bcdUSB", tr_w16(d + 2));
    tr_printf(t, "  %-20s 0x%02X (%s)\n", "bDeviceClass", (unsigned int)d[4],
              tr_class_name(d[4]));
    tr_printf(t, "  %-20s 0x%02X\n", "bDeviceSubClass", (unsigned int)d[5]);
    tr_printf(t, "  %-20s 0x%02X\n", "bDeviceProtocol", (unsigned int)d[6]);
    tr_printf(t, "  %-20s %u\n", "bMaxPacketSize0", (unsigned int)d[7]);
    tr_printf(t, "  %-20s 0x%04X\n", "idVendor", tr_w16(d + 8));
    tr_printf(t, "  %-20s 0x%04X\n", "idProduct", tr_w16(d + 10));
    tr_bcd(t, "bcdDevice", tr_w16(d + 12));
    tr_printf(t, "  %-20s %u\n", "iManufacturer", (unsigned int)d[14]);
    tr_printf(t, "  %-20s %u\n", "iProduct", (unsigned int)d[15]);
    tr_printf(t, "  %-20s %u\n", "iSerialNumber", (unsigned int)d[16]);
    tr_printf(t, "  %-20s %u\n", "bNumConfigurations", (unsigned int)d[17]);
    tr_hex(t, d, 18, 2);
}

static const char *tr_ep_type(unsigned int attr)
{
    switch (attr & 3U) {
    case 0:
        return "Control";
    case 1:
        return "Isochronous";
    case 2:
        return "Bulk";
    default:
        return "Interrupt";
    }
}

/* The context a descriptor is read in: the endpoint a SuperSpeed
 * companion follows, and whether the interface is UAS (class 08, protocol
 * 62), whose 0x24 descriptors are Pipe Usage descriptors. */
static const char *tr_uas_pipe(unsigned int id)
{
    switch (id) {
    case 1:
        return "command";
    case 2:
        return "status";
    case 3:
        return "data-in";
    case 4:
        return "data-out";
    default:
        return "pipe not known";
    }
}

#define TR_NO_EP 0xFFFFU    /* a companion that follows no valid endpoint */

static void tr_one_desc(TR_TEXT *t, const unsigned char *d, unsigned int len,
                        unsigned int epAttr, int uas)
{
    unsigned int type = d[1];

    switch (type) {
    case 0x02:
        if (len < 9) {
            break;
        }
        tr_put(t, "Configuration descriptor\n");
        tr_printf(t, "  %-20s %u\n", "wTotalLength", tr_w16(d + 2));
        tr_printf(t, "  %-20s %u\n", "bNumInterfaces", (unsigned int)d[4]);
        tr_printf(t, "  %-20s %u\n", "bConfigurationValue", (unsigned int)d[5]);
        tr_printf(t, "  %-20s %u\n", "iConfiguration", (unsigned int)d[6]);
        tr_printf(t, "  %-20s 0x%02X (%s%s)\n", "bmAttributes",
                  (unsigned int)d[7],
                  (d[7] & 0x40) ? "self-powered" : "bus-powered",
                  (d[7] & 0x20) ? ", remote wakeup" : "");
        tr_printf(t, "  %-20s %u (units of 2 mA, 8 mA at SuperSpeed)\n",
                  "bMaxPower", (unsigned int)d[8]);
        return;
    case 0x04:
        if (len < 9) {
            break;
        }
        tr_put(t, "Interface descriptor\n");
        tr_printf(t, "  %-20s %u\n", "bInterfaceNumber", (unsigned int)d[2]);
        tr_printf(t, "  %-20s %u\n", "bAlternateSetting", (unsigned int)d[3]);
        tr_printf(t, "  %-20s %u\n", "bNumEndpoints", (unsigned int)d[4]);
        tr_printf(t, "  %-20s 0x%02X (%s)\n", "bInterfaceClass",
                  (unsigned int)d[5], tr_class_name(d[5]));
        tr_printf(t, "  %-20s 0x%02X\n", "bInterfaceSubClass", (unsigned int)d[6]);
        tr_printf(t, "  %-20s 0x%02X\n", "bInterfaceProtocol", (unsigned int)d[7]);
        tr_printf(t, "  %-20s %u\n", "iInterface", (unsigned int)d[8]);
        return;
    case 0x05: {
        unsigned int mps;
        if (len < 7) {
            break;
        }
        mps = tr_w16(d + 4);
        tr_put(t, "Endpoint descriptor\n");
        tr_printf(t, "  %-20s 0x%02X (%s %u)\n", "bEndpointAddress",
                  (unsigned int)d[2], (d[2] & 0x80) ? "IN" : "OUT",
                  (unsigned int)(d[2] & 0x0F));
        tr_printf(t, "  %-20s 0x%02X (%s)\n", "bmAttributes", (unsigned int)d[3],
                  tr_ep_type(d[3]));
        tr_printf(t, "  %-20s 0x%04X (%u bytes", "wMaxPacketSize", mps,
                  mps & 0x7FFU);
        if ((mps >> 11) & 3U) {
            tr_printf(t, ", %u extra per microframe", (mps >> 11) & 3U);
        }
        tr_put(t, ")\n");
        tr_printf(t, "  %-20s %u\n", "bInterval", (unsigned int)d[6]);
        return;
    }
    case 0x0B:
        if (len < 8) {
            break;
        }
        tr_put(t, "Interface association descriptor\n");
        tr_printf(t, "  %-20s %u\n", "bFirstInterface", (unsigned int)d[2]);
        tr_printf(t, "  %-20s %u\n", "bInterfaceCount", (unsigned int)d[3]);
        tr_printf(t, "  %-20s 0x%02X (%s)\n", "bFunctionClass",
                  (unsigned int)d[4], tr_class_name(d[4]));
        tr_printf(t, "  %-20s 0x%02X\n", "bFunctionSubClass", (unsigned int)d[5]);
        tr_printf(t, "  %-20s 0x%02X\n", "bFunctionProtocol", (unsigned int)d[6]);
        tr_printf(t, "  %-20s %u\n", "iFunction", (unsigned int)d[7]);
        return;
    case 0x30:
        if (len < 6) {
            break;
        }
        tr_put(t, "SuperSpeed endpoint companion descriptor\n");
        tr_printf(t, "  %-20s %u\n", "bMaxBurst", (unsigned int)d[2]);
        if (epAttr == TR_NO_EP) {
            tr_printf(t, "  %-20s 0x%02X (not after an endpoint)\n",
                      "bmAttributes", (unsigned int)d[3]);
        } else if ((epAttr & 3U) == 2U) {
            unsigned int s = d[3] & 0x1FU;
            if (s == 0) {
                tr_printf(t, "  %-20s 0x%02X (no streams)\n", "bmAttributes",
                          (unsigned int)d[3]);
            } else if (s <= 16) {
                tr_printf(t, "  %-20s 0x%02X (MaxStreams %u: %lu streams)\n",
                          "bmAttributes", (unsigned int)d[3], s, 1UL << s);
            } else {
                tr_printf(t, "  %-20s 0x%02X (MaxStreams %u: reserved)\n",
                          "bmAttributes", (unsigned int)d[3], s);
            }
        } else if ((epAttr & 3U) == 1U) {
            unsigned int m = d[3] & 3U;
            if (d[3] & 0x80U) {
                tr_printf(t, "  %-20s 0x%02X (a SuperSpeedPlus isochronous "
                          "companion follows; Mult is ignored)\n",
                          "bmAttributes", (unsigned int)d[3]);
            } else if (m == 3) {
                tr_printf(t, "  %-20s 0x%02X (Mult 3: reserved)\n",
                          "bmAttributes", (unsigned int)d[3]);
            } else {
                tr_printf(t, "  %-20s 0x%02X (Mult %u: up to %u bursts per "
                          "service interval, each of up to %u packets)\n",
                          "bmAttributes", (unsigned int)d[3], m, m + 1U,
                          (unsigned int)d[2] + 1U);
            }
        } else {
            tr_printf(t, "  %-20s 0x%02X\n", "bmAttributes", (unsigned int)d[3]);
        }
        tr_printf(t, "  %-20s %u\n", "wBytesPerInterval", tr_w16(d + 4));
        return;
    case 0x31:
        if (len < 8) {
            break;
        }
        tr_put(t, "SuperSpeedPlus isochronous endpoint companion descriptor\n");
        tr_printf(t, "  %-20s %lu\n", "dwBytesPerInterval",
                  (unsigned long)tr_d32(d + 4));
        return;
    case 0x21:
        if (len < 6) {
            break;
        }
        tr_put(t, "HID descriptor\n");
        tr_bcd(t, "bcdHID", tr_w16(d + 2));
        tr_printf(t, "  %-20s %u\n", "bCountryCode", (unsigned int)d[4]);
        tr_printf(t, "  %-20s %u\n", "bNumDescriptors", (unsigned int)d[5]);
        if (len >= 9) {
            tr_printf(t, "  %-20s 0x%02X, %u bytes\n", "report descriptor",
                      (unsigned int)d[6], tr_w16(d + 7));
        }
        return;
    case 0x24:
        if (uas && len >= 4) {
            tr_put(t, "Pipe usage descriptor (UAS)\n");
            tr_printf(t, "  %-20s %u (%s)\n", "bPipeID", (unsigned int)d[2],
                      tr_uas_pipe(d[2]));
            return;
        }
        tr_printf(t, "Class-specific interface descriptor (subtype 0x%02X)\n",
                  len >= 3 ? (unsigned int)d[2] : 0U);
        return;
    case 0x25:
        tr_printf(t, "Class-specific endpoint descriptor (subtype 0x%02X)\n",
                  len >= 3 ? (unsigned int)d[2] : 0U);
        return;
    default:
        tr_printf(t, "Descriptor of type 0x%02X\n", type);
        return;
    }
    tr_printf(t, "Descriptor of type 0x%02X, too short (%u bytes)\n", type, len);
}

void tr_dec_config(TR_TEXT *t, const unsigned char *d, size_t n)
{
    size_t o = 0;
    size_t total;
    unsigned int epAttr = TR_NO_EP;
    int uas = 0;

    if (n < 9 || d[1] != 0x02 || d[0] < 9 || d[0] > n) {
        tr_put(t, "Configuration descriptor: short or malformed\n");
        tr_hex(t, d, n, 2);
        return;
    }
    total = tr_w16(d + 2);
    if (total > n) {
        tr_printf(t, "(wTotalLength %u, only %u bytes read)\n",
                  (unsigned int)total, (unsigned int)n);
        total = n;
    }
    while (o + 2 <= total) {
        unsigned int len = d[o];
        if (len < 2 || o + len > total) {
            tr_printf(t, "Malformed descriptor at offset %u (length %u)\n",
                      (unsigned int)o, len);
            break;
        }
        if (d[o + 1] == 0x04) {
            /* A new interface: nothing of the last one carries over. */
            uas = len >= 9 && d[o + 5] == 0x08 && d[o + 7] == 0x62;
            epAttr = TR_NO_EP;
        }
        tr_one_desc(t, d + o, len, d[o + 1] == 0x30 ? epAttr : TR_NO_EP, uas);
        /* A companion is read only right after a valid endpoint. */
        epAttr = (d[o + 1] == 0x05 && len >= 7) ? d[o + 3] : TR_NO_EP;
        tr_hex(t, d + o, len, 2);
        o += len;
    }
    /* Record 0012, D2: the bytes the loop did not list, from where it stopped */
    if (o < total) {
        if (o + 2 > total) {
            tr_printf(t, "%u bytes at offset %u: too short for a descriptor\n",
                      (unsigned int)(total - o), (unsigned int)o);
        }
        tr_hex(t, d + o, total - o, 2);
    }
}

static void tr_lse(TR_TEXT *t, TR_U32 attr)
{
    static const char *const unit[4] = { "bit/s", "kbit/s", "Mbit/s", "Gbit/s" };
    static const char *const st[4] = {
        "symmetric", "asymmetric receive", "symmetric (transmit)",
        "asymmetric transmit"
    };
    tr_printf(t, "    sublink speed id %lu: %lu %s, %s, %s\n",
              (unsigned long)(attr & 0xFUL), (unsigned long)(attr >> 16),
              unit[(attr >> 4) & 3UL], st[(attr >> 6) & 3UL],
              ((attr >> 14) & 3UL) == 1 ? "SuperSpeedPlus" : "SuperSpeed");
}

void tr_dec_bos(TR_TEXT *t, const unsigned char *d, size_t n)
{
    size_t o;
    size_t total;

    if (n < 5 || d[1] != 0x0F || d[0] < 5 || d[0] > n) {
        tr_put(t, "BOS descriptor: short or malformed\n");
        tr_hex(t, d, n, 2);
        return;
    }
    total = tr_w16(d + 2);
    tr_put(t, "BOS descriptor\n");
    tr_printf(t, "  %-20s %u\n", "wTotalLength", (unsigned int)total);
    tr_printf(t, "  %-20s %u\n", "bNumDeviceCaps", (unsigned int)d[4]);
    tr_hex(t, d, d[0], 2);
    if (total > n) {
        tr_printf(t, "(only %u bytes read)\n", (unsigned int)n);
        total = n;
    }
    o = d[0];
    while (o + 3 <= total) {
        unsigned int len = d[o];
        const unsigned char *c = d + o;
        if (len < 3 || o + len > total) {
            tr_printf(t, "Malformed capability at offset %u (length %u)\n",
                      (unsigned int)o, len);
            break;
        }
        if (c[1] != 0x10) {
            tr_printf(t, "Descriptor of type 0x%02X in the BOS\n",
                      (unsigned int)c[1]);
        } else if (c[2] == 0x02 && len >= 7) {
            TR_U32 a = tr_d32(c + 3);
            tr_put(t, "USB 2.0 extension capability\n");
            tr_printf(t, "  %-20s 0x%08lX (%s)\n", "bmAttributes",
                      (unsigned long)a, (a & 2UL) ? "LPM" : "no LPM");
        } else if (c[2] == 0x03 && len >= 10) {
            unsigned int s = tr_w16(c + 4);
            tr_put(t, "SuperSpeed capability\n");
            tr_printf(t, "  %-20s 0x%02X\n", "bmAttributes", (unsigned int)c[3]);
            tr_printf(t, "  %-20s 0x%04X (%s%s%s%s)\n", "wSpeedsSupported", s,
                      (s & 1U) ? "low " : "", (s & 2U) ? "full " : "",
                      (s & 4U) ? "high " : "", (s & 8U) ? "5 Gbit/s" : "");
            tr_printf(t, "  %-20s %u\n", "bFunctionalitySupport",
                      (unsigned int)c[6]);
            tr_printf(t, "  %-20s %u us\n", "bU1DevExitLat", (unsigned int)c[7]);
            tr_printf(t, "  %-20s %u us\n", "wU2DevExitLat", tr_w16(c + 8));
        } else if (c[2] == 0x04 && len >= 20) {
            int k;
            tr_put(t, "Container ID capability\n  ");
            for (k = 0; k < 16; k++) {
                tr_printf(t, "%02X", (unsigned int)c[4 + k]);
                if (k == 3 || k == 5 || k == 7 || k == 9) {
                    tr_ch(t, '-');
                }
            }
            tr_ch(t, '\n');
        } else if (c[2] == 0x0A && len >= 12) {
            TR_U32 a = tr_d32(c + 4);
            unsigned int f = tr_w16(c + 8);
            TR_U32 count = (a & 0x1FUL) + 1;
            TR_U32 i;
            tr_put(t, "SuperSpeedPlus capability\n");
            tr_printf(t, "  %-20s 0x%08lX (%lu sublink speed attributes)\n",
                      "bmAttributes", (unsigned long)a, (unsigned long)count);
            tr_printf(t, "  %-20s 0x%04X (minimum id %u, rx lanes %u, tx lanes %u)\n",
                      "wFunctionalitySupport", f, f & 0xFU, (f >> 8) & 0xFU,
                      (f >> 12) & 0xFU);
            for (i = 0; i < count; i++) {
                if (12 + 4 * i + 4 > len) {
                    tr_put(t, "    (attributes cut short)\n");
                    break;
                }
                tr_lse(t, tr_d32(c + 12 + 4 * i));
            }
        } else {
            tr_printf(t, "Device capability 0x%02X\n", (unsigned int)c[2]);
        }
        tr_hex(t, c, len, 2);
        o += len;
    }
    /* Record 0012, D2: the bytes the loop did not list, from where it stopped */
    if (o < total) {
        if (o + 3 > total) {
            tr_printf(t, "%u bytes at offset %u: too short for a descriptor\n",
                      (unsigned int)(total - o), (unsigned int)o);
        }
        tr_hex(t, d + o, total - o, 2);
    }
}
