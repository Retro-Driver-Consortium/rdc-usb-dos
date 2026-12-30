/* Camera interface claims and admission estimates (question 1034). */
#include <stdio.h>
#include <string.h>
#include "rdcucamp.h"
#undef RDCU_E_IO
#undef RDCU_E_BUSY
#include "rdcucamg.h"

static unsigned checks, failures;

#define CHECK(cond) do { \
    ++checks; \
    if (!(cond)) { ++failures; printf("FAIL %u: %s\n", (unsigned)__LINE__, #cond); } \
} while (0)

static UCHAR cfg[512];
static unsigned len;
static RDCU_DEV_INFO di;
static WINUSB_VID_START in;
static WINUSB_VID_FORMAT format;
static WINUSB_VID_FRAME frame;
static RDCUVD_PLAN plan;

static UCHAR *desc(unsigned size, unsigned type)
{
    UCHAR *d = cfg + len;
    memset(d, 0, size);
    d[0] = (UCHAR)size;
    d[1] = (UCHAR)type;
    len += size;
    return d;
}

static UCHAR *iface(unsigned num, unsigned alt, unsigned subclass)
{
    UCHAR *d = desc(9, 4);
    d[2] = (UCHAR)num;
    d[3] = (UCHAR)alt;
    d[5] = 0x0E;
    d[6] = (UCHAR)subclass;
    return d;
}

static UCHAR *endpoint(unsigned address, unsigned type, unsigned packet, unsigned interval)
{
    UCHAR *d = desc(7, 5);
    d[2] = (UCHAR)address;
    d[3] = (UCHAR)type;
    d[4] = (UCHAR)packet;
    d[5] = (UCHAR)(packet >> 8);
    d[6] = (UCHAR)interval;
    return d;
}

static UCHAR *companion(unsigned payload)
{
    UCHAR *d = desc(6, 0x30);
    d[4] = (UCHAR)payload;
    d[5] = (UCHAR)(payload >> 8);
    return d;
}

static void claims(void)
{
    UCHAR *vc, *header, *other, *vs;

    len = 0;
    desc(9, 2);
    vc = iface(0, 0, 1);
    header = desc(13, 0x24);
    header[2] = 1;
    header[11] = 1;
    header[12] = 7;
    iface(7, 1, 2);
    other = iface(3, 0, 2);
    vs = iface(7, 0, 2);
    CHECK(rdcu_cam_stream_iface(vc, cfg, cfg + len) == 7);
    CHECK(rdcu_cam_stream_iface(vc, cfg, cfg + len - 1) == 256);
    vs[6] = 1;
    CHECK(rdcu_cam_stream_iface(vc, cfg, cfg + len) == 256);
    vs[6] = 2;
    vs[5] = 0x0F;
    CHECK(rdcu_cam_stream_iface(vc, cfg, cfg + len) == 256);
    vs[5] = 0x0E;

    other[5] = 0x0F;
    header[11] = 0;
    CHECK(rdcu_cam_stream_iface(vc, cfg, cfg + len) == 7);
    other[5] = 0x0E;
    CHECK(rdcu_cam_stream_iface(vc, cfg, cfg + len) == 3);
    header[11] = 1;
    header[2] = 2;
    CHECK(rdcu_cam_stream_iface(vc, cfg, cfg + len) == 3);
    header[2] = 1;
    header[1] = 0x25;
    CHECK(rdcu_cam_stream_iface(vc, cfg, cfg + len) == 3);
    header[1] = 0x24;

    len = 0;
    vc = iface(0, 0, 1);
    header = desc(12, 0x24);
    header[2] = header[11] = 1;
    iface(4, 0, 2);
    CHECK(rdcu_cam_stream_iface(vc, cfg, cfg + len) == 4);
    header = desc(13, 0x24);
    header[2] = header[11] = 1;
    header[12] = 8;
    iface(8, 0, 2);
    CHECK(rdcu_cam_stream_iface(vc, cfg, cfg + len) == 4);
    cfg[0] = 0;
    CHECK(rdcu_cam_stream_iface(vc, cfg, cfg + len) == 256);
    cfg[0] = 9;
    CHECK(rdcu_cam_stream_iface(vc, cfg, cfg + 1) == 256);
}

/* The mirror of the video core's IsoTransfers (rdcuvdco.c) on inputs whose
   counts are worked by hand. The span is packets x service; the count is the
   smallest from six (or the limit) whose whole milliseconds reach the queue;
   past the limit the packets double while they stay within max_packets,
   else the limit is taken. XferMax 0 is the core's 16, above 64 is 64. */
static ULONG mirror(ULONG queue_ms, ULONG xfer_max, ULONG service_us, ULONG max_packets,
                    ULONG packets, ULONG *out)
{
    ULONG n = rdcu_cam_iso_transfers(queue_ms, xfer_max, service_us, max_packets, &packets);
    *out = packets;
    return n;
}

static void mirrors(void)
{
    ULONG k;
    /* 640 x 480 YUY2 on EHCI or xHCI: 3,072-byte packets, 65,536 / 3,072 = 21
       per transfer, a span of 21 x 125 = 2,625 us; 40 transfers are 105 ms,
       short of 150 (and of 320), and 21 > 21 / 2 keeps the packets: 40. */
    CHECK(mirror(150, 40, 125, 21, 21, &k) == 40 && k == 21);
    CHECK(mirror(320, 40, 125, 21, 21, &k) == 40 && k == 21);
    /* 1,024-byte packets: 64 per transfer at most, 32 asked; 4 ms a transfer,
       37 give 148 ms and 38 give 152. */
    CHECK(mirror(150, 40, 125, 64, 32, &k) == 38 && k == 32);
    /* At the limit exactly: 40 x 4 = 160 ms. */
    CHECK(mirror(160, 40, 125, 64, 32, &k) == 40 && k == 32);
    /* One past it: 32 <= 64 / 2 doubles to 64, 8 ms a transfer, 20 give 160
       and 21 give 168. */
    CHECK(mirror(161, 40, 125, 64, 32, &k) == 21 && k == 64);
    CHECK(mirror(320, 40, 125, 64, 32, &k) == 40 && k == 64);
    /* XferMax 0 and 16: the core's 16. 16 x 4 = 64 ms, doubled 16 x 8 = 128,
       then 64 > 32: the limit, with 64 packets. */
    CHECK(mirror(150, 0, 125, 64, 32, &k) == 16 && k == 64);
    CHECK(mirror(150, 16, 125, 64, 32, &k) == 16 && k == 64);
    /* Above the ceiling: 64. 2.625 x 57 = 149.6 and 2.625 x 58 = 152.25 ms;
       for 320 ms no count to 64 reaches it (168 ms), so 64. */
    CHECK(mirror(150, 64, 125, 21, 21, &k) == 58 && k == 21);
    CHECK(mirror(150, 200, 125, 21, 21, &k) == 58 && k == 21);
    CHECK(mirror(320, 200, 125, 21, 21, &k) == 64 && k == 21);
    /* Whole milliseconds with the remainder: 2.625 x 38 = 99.75 is 99 ms,
       2.625 x 39 = 102.375 is 102 ms. */
    CHECK(mirror(100, 40, 125, 21, 21, &k) == 39 && k == 21);
    /* No queue asked: six, or the limit when lower. */
    CHECK(mirror(0, 40, 125, 21, 21, &k) == 6 && k == 21);
    CHECK(mirror(0, 0, 125, 21, 21, &k) == 6);
    CHECK(mirror(0, 3, 125, 21, 21, &k) == 3);
    /* Full speed: 16 packets of 1 ms, 9 give 144 ms and 10 give 160. */
    CHECK(mirror(150, 40, 1000, 64, 16, &k) == 10 && k == 16);
    /* A limit of 3: 48 ms, doubled 96, doubled again 192 ms. */
    CHECK(mirror(150, 3, 1000, 64, 16, &k) == 3 && k == 64);
    /* A queue no limit reaches: 32 doubles once, then 64 > 32. */
    CHECK(mirror(0xFFFFFFFFUL, 40, 125, 64, 32, &k) == 40 && k == 64);
}

static UCHAR vs_endpoint = 0x81;

/* The descriptors under test after another streaming interface, whose input
   header names another endpoint, and the streaming interface's alternate 0
   and its input header, which names the endpoint. */
static unsigned preview_hc = RDCU_CAM_HC_EHCI;
static ULONG preview_ms = 320;

static RDCUCL_STATUS preview(ULONG max_transfer)
{
    static UCHAR whole[44 + sizeof(cfg)];
    UCHAR *own = whole + 22;
    static const UCHAR *const none = NULL;
    const UCHAR *config = di.Config;
    RDCUCL_STATUS rc;
    memset(whole, 0, 44);
    whole[0] = 9; whole[1] = 4; whole[2] = 5; whole[5] = 0x0E; whole[6] = 2;
    whole[9] = 13; whole[10] = 0x24; whole[11] = 1; whole[15] = 0x8F;
    own[0] = 9; own[1] = 4; own[2] = 7; own[5] = 0x0E; own[6] = 2;
    own[9] = 13; own[10] = 0x24; own[11] = 1; own[15] = vs_endpoint;
    memcpy(whole + 44, cfg, len);
    if (config != none) di.Config = whole;
    di.ConfigLength = len + 44;
    memset(&plan, 0xA5, sizeof(plan));
    rc = rdcu_cam_plan_preview(&di, 7, &in, &format, &frame, max_transfer, preview_hc, preview_ms, &plan);
    di.Config = config;
    return rc;
}

static void previews(void)
{
    UCHAR *d, *ss;
    unsigned interval;
    ULONG service;

    di.Config = cfg;
    di.Speed = RDCU_SPEED_FULL;
    format.FourCC = 0;                  /* no size of its own */
    in.Interval = 10000;
    frame.MaxFrameSize = 400;
    len = 0;
    iface(7, 0, 2);
    d = endpoint(0x81, 6, 512, 1);
    CHECK(preview(RDCUCL_AC_MAX_TRANSFER) == RDCUCL_OK);
    CHECK(plan.FourCC == format.FourCC && plan.FrameBytes == 400);
    CHECK(plan.FrameAlloc == 4496 && plan.Frames == 3 && plan.Speed == RDCU_SPEED_FULL);
    CHECK(!plan.Iso && plan.Transfers == 6 && !plan.Packets && !plan.PacketBytes);
    CHECK(plan.TransferBytes == 2);        /* the least: only the probe says the size */
    di.Config = NULL;
    CHECK(preview(RDCUCL_AC_MAX_TRANSFER) == RDCUCL_E_GONE);
    di.Config = cfg;
    frame.MaxFrameSize = 0;
    CHECK(preview(RDCUCL_AC_MAX_TRANSFER) == RDCUCL_E_NOMEM);
    frame.MaxFrameSize = 0x1000000UL;
    CHECK(preview(RDCUCL_AC_MAX_TRANSFER) == RDCUCL_OK);
    frame.MaxFrameSize++;
    CHECK(preview(RDCUCL_AC_MAX_TRANSFER) == RDCUCL_E_NOMEM);
    frame.MaxFrameSize = 400;
    cfg[3] = 1;
    CHECK(preview(RDCUCL_AC_MAX_TRANSFER) == RDCUCL_E_NOT_SUPPLIED);
    cfg[3] = 0;
    d[3] = 1;
    CHECK(preview(RDCUCL_AC_MAX_TRANSFER) == RDCUCL_E_NOT_SUPPLIED);
    d[3] = 2;
    d[0] = 6;
    CHECK(preview(RDCUCL_AC_MAX_TRANSFER) == RDCUCL_E_NOT_SUPPLIED);
    d[0] = 7;
    d[2] = 1;
    CHECK(preview(RDCUCL_AC_MAX_TRANSFER) == RDCUCL_E_NOT_SUPPLIED);
    d[2] = 0x81;
    --len;
    CHECK(preview(RDCUCL_AC_MAX_TRANSFER) == RDCUCL_E_NOT_SUPPLIED);
    ++len;
    cfg[2] = 8;
    CHECK(preview(RDCUCL_AC_MAX_TRANSFER) == RDCUCL_E_NOT_SUPPLIED);
    len = 0;
    iface(8, 0, 2);
    d = desc(8, 4);
    d[2] = 7;
    endpoint(0x81, 2, 512, 1);
    CHECK(preview(RDCUCL_AC_MAX_TRANSFER) == RDCUCL_E_NOT_SUPPLIED);

    /* Each packet carries 2 bytes less than its size, the smallest payload
       header. */
    len = 0;
    iface(7, 1, 2);
    endpoint(0x81, 1, 802, 1);
    iface(7, 2, 2);
    endpoint(0x81, 1, 402, 1);
    iface(7, 3, 2);
    endpoint(0x81, 1, 202, 1);
    iface(7, 4, 2);
    endpoint(0x81, 1, 902, 1);
    iface(8, 1, 2);
    endpoint(0x81, 1, 403, 1);
    CHECK(preview(RDCUCL_AC_MAX_TRANSFER) == RDCUCL_OK);
    CHECK(plan.Iso && plan.PacketBytes == 402);
    CHECK(plan.Transfers == 8 && plan.Packets == 16 && plan.QueuedUs == 128000);
    CHECK(plan.TransferBytes == 6432);
    frame.MaxFrameSize = 401;
    CHECK(preview(RDCUCL_AC_MAX_TRANSFER) == RDCUCL_OK && plan.PacketBytes == 802);
    frame.MaxFrameSize = 901;
    CHECK(preview(RDCUCL_AC_MAX_TRANSFER) == RDCUCL_OK && plan.PacketBytes == 902);
    frame.MaxFrameSize = 801;
    in.Interval = 20000;
    CHECK(preview(RDCUCL_AC_MAX_TRANSFER) == RDCUCL_OK && plan.PacketBytes == 802);
    /* The frame's own time decides, not whole milliseconds: 801 bytes over
       2.0024 ms are just too many for 400 a ms, over 2.0025 ms not. */
    in.Interval = 19999;
    CHECK(preview(RDCUCL_AC_MAX_TRANSFER) == RDCUCL_OK && plan.PacketBytes == 802);
    in.Interval = 20024;
    CHECK(preview(RDCUCL_AC_MAX_TRANSFER) == RDCUCL_OK && plan.PacketBytes == 802);
    in.Interval = 20025;
    CHECK(preview(RDCUCL_AC_MAX_TRANSFER) == RDCUCL_OK && plan.PacketBytes == 402);
    /* No interval given is taken as 1 ms. */
    frame.MaxFrameSize = 400;
    in.Interval = 0;
    CHECK(preview(RDCUCL_AC_MAX_TRANSFER) == RDCUCL_OK && plan.PacketBytes == 402);
    frame.MaxFrameSize = 801;
    in.Interval = 9999;
    CHECK(preview(RDCUCL_AC_MAX_TRANSFER) == RDCUCL_OK && plan.PacketBytes == 902);
    in.Interval = 10000;

    len = 0;
    iface(7, 1, 2);
    endpoint(0x81, 1, 202, 2);
    iface(7, 2, 2);
    endpoint(0x81, 1, 402, 1);
    frame.MaxFrameSize = 101;
    CHECK(preview(RDCUCL_AC_MAX_TRANSFER) == RDCUCL_OK && plan.PacketBytes == 402);
    CHECK(plan.EpInterval == 1);
    frame.MaxFrameSize = 100;
    CHECK(preview(RDCUCL_AC_MAX_TRANSFER) == RDCUCL_OK && plan.PacketBytes == 202);
    /* What admission's rate check reads: the chosen endpoint's interval,
       the frame's size and interval, and no payload before the probe. */
    CHECK(plan.EpInterval == 2 && plan.Interval == 10000);
    frame.Width = 321;
    frame.Height = 243;
    CHECK(preview(RDCUCL_AC_MAX_TRANSFER) == RDCUCL_OK);
    CHECK(plan.Width == 321 && plan.Height == 243 && !plan.Payload && plan.EpInterval == 2);
    frame.Width = frame.Height = 0;
    frame.MaxFrameSize = 101;
    len = 0;
    iface(7, 1, 2);
    endpoint(0x81, 1, 202, 2);
    iface(7, 2, 2);
    endpoint(0x81, 1, 101, 1);
    CHECK(preview(RDCUCL_AC_MAX_TRANSFER) == RDCUCL_OK && plan.PacketBytes == 202);

    len = 0;
    iface(7, 1, 2);
    d = endpoint(0x81, 5, 1000, 1);
    CHECK(preview(14999) == RDCUCL_OK && plan.Packets == 14 && plan.Transfers == 9);
    CHECK(preview(15000) == RDCUCL_OK && plan.Packets == 15 && plan.Transfers == 8);
    CHECK(plan.QueuedUs == 120000 && plan.TransferBytes == 15000);
    CHECK(preview(999) == RDCUCL_E_NOBW);
    CHECK(preview(1000) == RDCUCL_OK && plan.Packets == 1 && plan.Transfers == 29);
    CHECK(preview(16000) == RDCUCL_OK && plan.Packets == 16);
    CHECK(preview(17000) == RDCUCL_OK && plan.Packets == 16);
    for (interval = 2, service = 2000; interval <= 16; ++interval, service *= 2) {
        d[6] = (UCHAR)interval;
        CHECK(preview(RDCUCL_AC_MAX_TRANSFER) == RDCUCL_OK);
        CHECK(plan.Transfers == 6 && plan.Packets == 16 && plan.QueuedUs == 96 * service);
    }
    /* A reserved interval is served at the shortest, as the core has it. */
    d[6] = 17;
    CHECK(preview(RDCUCL_AC_MAX_TRANSFER) == RDCUCL_OK && plan.Transfers == 8 && plan.QueuedUs == 128000);
    d[6] = 0;
    CHECK(preview(RDCUCL_AC_MAX_TRANSFER) == RDCUCL_OK && plan.Transfers == 8 && plan.QueuedUs == 128000);
    d[6] = 1;
    /* UHCI takes 4,096 bytes whole: 4 packets of the largest size, 116 ms. */
    d[4] = 0xFF;
    d[5] = 3;
    CHECK(preview(4096) == RDCUCL_OK && plan.PacketBytes == 1023);
    CHECK(plan.Packets == 4 && plan.Transfers == 29 && plan.QueuedUs == 116000);
    d[4] = d[5] = 0;
    CHECK(preview(RDCUCL_AC_MAX_TRANSFER) == RDCUCL_E_NOT_SUPPLIED);

    di.Speed = RDCU_SPEED_HIGH;
    len = 0;
    iface(7, 1, 2);
    d = endpoint(0x81, 1, 1024 | (2 << 11), 2);
    CHECK(preview(RDCUCL_AC_MAX_TRANSFER) == RDCUCL_OK && plan.PacketBytes == 3072);
    CHECK(plan.Packets == 21 && plan.Transfers == 23 && plan.QueuedUs == 120750);
    d[5] = 12;
    CHECK(preview(RDCUCL_AC_MAX_TRANSFER) == RDCUCL_OK && plan.PacketBytes == 2048);
    d[5] = 2;
    d[6] = 5;
    CHECK(preview(RDCUCL_AC_MAX_TRANSFER) == RDCUCL_OK);
    CHECK(plan.Packets == 32 && plan.Transfers == 6 && plan.QueuedUs == 336000);   /* 168 of 192 granted */
    d[6] = 2;
    CHECK(preview(63 * 512UL) == RDCUCL_OK && plan.Packets == 32 && plan.Transfers == 15);
    CHECK(preview(64 * 512UL) == RDCUCL_OK && plan.Packets == 32 && plan.Transfers == 15);
    CHECK(plan.QueuedUs == 120000 && plan.TransferBytes == 16384);
    d[6] = 1;
    CHECK(preview(RDCUCL_AC_MAX_TRANSFER) == RDCUCL_OK);
    CHECK(plan.Packets == 64 && plan.Transfers == 15 && plan.QueuedUs == 120000);

    d[5] = 20;
    frame.MaxFrameSize = 640UL * 480 * 2;
    in.Interval = 333333;
    CHECK(preview(65536UL) == RDCUCL_OK && plan.PacketBytes == 3072);
    CHECK(plan.Packets == 21 && plan.Transfers == 29 && plan.QueuedUs == 76125);
    CHECK(preview(20UL * 3072) == RDCUCL_OK && plan.QueuedUs == 72500);
    CHECK(preview(19UL * 3072) == RDCUCL_OK && plan.QueuedUs == 68875);
    d[5] = 2;

    ss = companion(0x0456);
    CHECK(preview(RDCUCL_AC_MAX_TRANSFER) == RDCUCL_OK && plan.PacketBytes == 512);
    di.Speed = RDCU_SPEED_SUPER;
    CHECK(preview(RDCUCL_AC_MAX_TRANSFER) == RDCUCL_OK && plan.PacketBytes == 0x0456);
    --len;
    CHECK(preview(RDCUCL_AC_MAX_TRANSFER) == RDCUCL_OK && plan.PacketBytes == 512);
    ++len;
    ss[0] = 5;
    CHECK(preview(RDCUCL_AC_MAX_TRANSFER) == RDCUCL_OK && plan.PacketBytes == 512);
    ss[0] = 6;
    ss[1] = 0x31;
    CHECK(preview(RDCUCL_AC_MAX_TRANSFER) == RDCUCL_OK && plan.PacketBytes == 512);
    /* No interval bytes said: the packet times its burst and multiplier. */
    ss[1] = 0x30;
    ss[4] = ss[5] = 0;
    ss[2] = 3;
    ss[3] = 0x81;
    CHECK(preview(RDCUCL_AC_MAX_TRANSFER) == RDCUCL_OK && plan.PacketBytes == 512 * 4 * 2);
}

/* Only the endpoint the input header names, and only the sizes the video core
   takes, decide the plan. */
static void endpoints(void)
{
    static const struct {
        ULONG speed;
        unsigned size, bytes;            /* bytes 0: left out */
    } sizes[] = {
        {RDCU_SPEED_HIGH, 0x0400, 1024}, {RDCU_SPEED_HIGH, 0x0800 | 512, 0}, {RDCU_SPEED_HIGH, 0x0800 | 513, 1026},
        {RDCU_SPEED_HIGH, 0x1000 | 682, 0}, {RDCU_SPEED_HIGH, 0x1000 | 683, 2049}, {RDCU_SPEED_HIGH, 0x1800 | 1024, 0},
        {RDCU_SPEED_HIGH, 0x2000 | 1024, 0}, {RDCU_SPEED_HIGH, 0x8000 | 1024, 0}, {RDCU_SPEED_HIGH, 0, 0},
        {RDCU_SPEED_FULL, 1023, 1023}, {RDCU_SPEED_FULL, 0x0800 | 1023, 0}, {RDCU_SPEED_FULL, 0x1000 | 1023, 0}
    };
    UCHAR *d;
    unsigned i;

    di.Config = cfg;
    di.Speed = RDCU_SPEED_HIGH;
    format.FourCC = WINUSB_FCC_YUY2;
    frame.Width = 160;
    frame.Height = 120;
    frame.MaxFrameSize = 38400;
    in.Interval = 333333;
    len = 0;
    iface(7, 1, 2);
    endpoint(0x82, 1, 200, 1);           /* another function's: would be the smallest */
    endpoint(0x81, 1, 512, 1);
    iface(7, 2, 2);
    endpoint(0x82, 1, 0x1400, 1);
    CHECK(preview(RDCUCL_AC_MAX_TRANSFER) == RDCUCL_OK && plan.PacketBytes == 512);
    vs_endpoint = 0x82;
    CHECK(preview(RDCUCL_AC_MAX_TRANSFER) == RDCUCL_OK && plan.PacketBytes == 200);
    vs_endpoint = 0x83;
    CHECK(preview(RDCUCL_AC_MAX_TRANSFER) == RDCUCL_E_NOT_SUPPLIED);
    for (i = 0; i < 3; ++i) {            /* endpoint 0, an OUT one, reserved bits */
        static const UCHAR bad[] = {0x80, 0x01, 0x91};
        vs_endpoint = bad[i];
        len = 0;
        iface(7, 1, 2);
        endpoint(bad[i], 1, 512, 1);
        CHECK(preview(RDCUCL_AC_MAX_TRANSFER) == RDCUCL_E_NOT_SUPPLIED);
    }
    vs_endpoint = 0x81;
    for (i = 0; i < sizeof(sizes) / sizeof(sizes[0]); ++i) {
        di.Speed = sizes[i].speed;
        len = 0;
        iface(7, 1, 2);
        endpoint(0x81, 1, sizes[i].size, 1);
        CHECK(preview(RDCUCL_AC_MAX_TRANSFER) == (sizes[i].bytes ? RDCUCL_OK : RDCUCL_E_NOT_SUPPLIED));
        if (sizes[i].bytes) CHECK(plan.PacketBytes == sizes[i].bytes);
    }
    /* A bulk endpoint with reserved size bits is left out too. */
    len = 0;
    iface(7, 0, 2);
    d = endpoint(0x81, 2, 512, 0);
    CHECK(preview(RDCUCL_AC_MAX_TRANSFER) == RDCUCL_OK && !plan.Iso);
    d[5] |= 0x20;
    CHECK(preview(RDCUCL_AC_MAX_TRANSFER) == RDCUCL_E_NOT_SUPPLIED);
}

/* The frame buffer the core allocates from the descriptor's size: at least
   an uncompressed frame, a JPEG frame between a quarter of a byte and a byte
   a pixel, plus 65,536; above 16 MB refused. */
static void frame_sizes(void)
{
    static const struct {
        ULONG fcc;
        USHORT width, height;
        ULONG advertised, bytes;         /* bytes 0: refused */
    } cases[] = {
        {WINUSB_FCC_YUY2, 160, 120, 0, 38400}, {WINUSB_FCC_YUY2, 160, 120, 38399, 38400},
        {WINUSB_FCC_YUY2, 160, 120, 38401, 38401}, {WINUSB_FCC_NV12, 160, 120, 100, 28800},
        {WINUSB_FCC_NV12, 3, 1, 1, 5}, {WINUSB_FCC_YUY2, 4096, 2048, 1, 0x1000000UL},
        {WINUSB_FCC_YUY2, 4096, 2049, 1, 0}, {WINUSB_FCC_YUY2, 65535, 32769, 1, 0},
        {WINUSB_FCC_NV12, 65535, 65535, 1, 0}, {WINUSB_FCC_MJPG, 640, 480, 614400, 372736},
        {WINUSB_FCC_MJPG, 640, 480, 372736, 372736}, {WINUSB_FCC_MJPG, 640, 480, 372735, 372735},
        {WINUSB_FCC_MJPG, 640, 480, 142336, 142336}, {WINUSB_FCC_MJPG, 640, 480, 142335, 142336},
        {WINUSB_FCC_MJPG, 640, 480, 0, 142336}, {WINUSB_FCC_MJPG, 65535, 65535, 1, 0},
        {0, 160, 120, 100, 100}, {0, 160, 120, 0, 0}
    };
    unsigned i;

    di.Config = cfg;
    di.Speed = RDCU_SPEED_HIGH;
    in.Interval = 333333;
    len = 0;
    iface(7, 0, 2);
    endpoint(0x81, 2, 512, 1);
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        format.FourCC = cases[i].fcc;
        frame.Width = cases[i].width;
        frame.Height = cases[i].height;
        frame.MaxFrameSize = cases[i].advertised;
        CHECK(preview(RDCUCL_AC_MAX_TRANSFER) == (cases[i].bytes ? RDCUCL_OK : RDCUCL_E_NOMEM));
        if (cases[i].bytes)
            CHECK(plan.FrameBytes == cases[i].bytes && plan.FrameAlloc == cases[i].bytes + 4096);
    }
}

/* usb-uvc's modes on a ladder of alternates, at 30 frames a second
   (333,333 x 100 ns, 33 whole ms). The preview takes the smallest alternate
   whose bytes a millisecond reach the frame's, else the largest. */
static void modes(void)
{
    static const USHORT widths[] = {160, 320, 640, 320, 640};
    static const USHORT heights[] = {120, 240, 480, 240, 480};
    /* The descriptors say w x h x 2; a JPEG frame is held to w x h + 65,536. */
    static const ULONG sizes[] = {38400, 153600, 614400, 142336, 372736};
    /* High speed, one microframe each: 1,024 bytes (8,192 a ms), 2 x 1,024
       (16,384) and 3 x 1,024 (24,576). The frames need 1,164, 4,655, 18,619,
       4,314 and 11,296 bytes a ms. */
    static const ULONG high[] = {1024, 1024, 3072, 1024, 2048};
    /* The largest transfer holds 64, 32 and 21 packets of them: 15 x 64, and
       the limit of 29 x 32 and 29 x 21, x 125 us. */
    static const ULONG packets[] = {64, 64, 21, 64, 32};
    static const ULONG transfers[] = {15, 15, 29, 15, 29};
    unsigned i;

    di.Config = cfg;
    /* 320 x 236 YUY2, 151,040 bytes every 18.75 ms, 150 microframes: 1,024
       bytes a microframe carry it (153,600), 3,072 are not needed. */
    di.Speed = RDCU_SPEED_HIGH;
    format.FourCC = WINUSB_FCC_YUY2;
    frame.Width = 320;
    frame.Height = 236;
    frame.MaxFrameSize = 151040;
    in.Interval = 187500;
    len = 0;
    iface(7, 1, 2);
    endpoint(0x81, 5, 0x1400, 1);
    iface(7, 2, 2);
    endpoint(0x81, 5, 0x0400, 1);
    CHECK(preview(RDCUCL_AC_MAX_TRANSFER) == RDCUCL_OK && plan.PacketBytes == 1024);
    /* A larger buffer than the frame is not streamed: the same alternate. */
    frame.MaxFrameSize = 200000;
    CHECK(preview(RDCUCL_AC_MAX_TRANSFER) == RDCUCL_OK && plan.PacketBytes == 1024);
    CHECK(plan.FrameBytes == 200000);
    in.Interval = 184735;                /* one unit short: 151,040 x 1,250 / 1,022 = 184,735.8 */
    CHECK(preview(RDCUCL_AC_MAX_TRANSFER) == RDCUCL_OK && plan.PacketBytes == 3072);
    in.Interval = 184736;
    CHECK(preview(RDCUCL_AC_MAX_TRANSFER) == RDCUCL_OK && plan.PacketBytes == 1024);

    in.Interval = 333333;
    for (i = 0; i < sizeof(sizes) / sizeof(sizes[0]); ++i) {
        format.FourCC = i < 3 ? WINUSB_FCC_YUY2 : WINUSB_FCC_MJPG;
        frame.Width = widths[i];
        frame.Height = heights[i];
        frame.MaxFrameSize = (ULONG)widths[i] * heights[i] * 2;
        di.Speed = RDCU_SPEED_HIGH;
        len = 0;
        iface(7, 1, 2);
        endpoint(0x81, 5, 0x0400, 1);
        iface(7, 2, 2);
        endpoint(0x81, 5, 0x0C00, 1);
        iface(7, 3, 2);
        endpoint(0x81, 5, 0x1400, 1);
        CHECK(preview(RDCUCL_AC_MAX_TRANSFER) == RDCUCL_OK && plan.Iso);
        CHECK(plan.PacketBytes == high[i] && plan.FrameAlloc == sizes[i] + 4096);
        CHECK(plan.Packets == packets[i] && plan.Transfers == transfers[i]);
        CHECK(plan.QueuedUs == packets[i] * transfers[i] * 125 &&
              plan.TransferBytes == packets[i] * high[i]);
        /* No largest transfer below: 64 packets of each, 15 x 8 ms. */
        CHECK(preview(0) == RDCUCL_OK && plan.Packets == 64 && plan.Transfers == 15);
        CHECK(plan.QueuedUs == 120000 && plan.TransferBytes == 64UL * high[i]);

        /* Full speed: 512 and 1,023 bytes a 1 ms frame. No mode fits 1,023
           bytes a ms, so the largest: 65,536 / 1,023 = 64 packets at most,
           16 asked, 8 x 16 ms. Admission refuses the YUY2 modes on the
           bus's rate, and Motion-JPEG where the camera's payload does not
           fit a packet (camgmod.c). */
        di.Speed = RDCU_SPEED_FULL;
        len = 0;
        iface(7, 1, 2);
        endpoint(0x81, 5, 512, 1);
        iface(7, 2, 2);
        endpoint(0x81, 5, 1023, 1);
        CHECK(preview(RDCUCL_AC_MAX_TRANSFER) == RDCUCL_OK && plan.Iso);
        CHECK(plan.PacketBytes == 1023 && plan.Packets == 16 && plan.Transfers == 8);
        CHECK(plan.QueuedUs == 128000 && plan.TransferBytes == 16368);
    }
}

/* The queue target, the xHCI grant and the admission's rule fit together
   (record 0036, question 1034): at 125 us, for every packet to 2,048 bytes,
   the plan covers the lateness, an 8 ms lead, the longest an xHCI states
   (IST in frames and one), 1 ms to submit,
   the restart lead and one transfer; and for every packet to 3,072 bytes it
   is no longer than what an xHCI pipe is to grant. */
static void target_fits(void)
{
    ULONG bytes, most = 0, least = 0xFFFFFFFFUL;
    for (bytes = 1; bytes <= 3072; ++bytes) {
        ULONG packets = 32, max_packets = 65536UL / bytes, transfers;
        if (max_packets > RDCUVD_PKT_MAX) max_packets = RDCUVD_PKT_MAX;
        if (packets > max_packets) packets = max_packets;
        transfers = rdcu_cam_iso_transfers(RDCU_CAM_QUEUE_MS, RDCU_CAM_XFER_MAX, 125, max_packets, &packets);
        if (transfers * packets > most) most = transfers * packets;
        if (bytes <= 2048 && (transfers - 1) * packets * 125 < least) least = (transfers - 1) * packets * 125;
    }
    CHECK(most <= RDCU_CAM_XHCI_PACKETS);
    CHECK(least >= RDCU_CAM_LATENESS_US + 8000 + 1000 + RDCU_CAM_RESTART_US);
    CHECK(most == 960 && least == 112000UL);
}

/* The core keeps an interface's first 16 isochronous alternates. */
static void kept_alternates(void)
{
    unsigned i;
    di.Config = cfg;
    di.Speed = RDCU_SPEED_FULL;
    format.FourCC = 0;
    in.Interval = 10000;
    frame.MaxFrameSize = 400;
    len = 0;
    for (i = 1; i <= 17; ++i) {
        iface(7, i, 2);
        /* The third has no payload and is none; one with a reserved interval
           counts; the last two just carry. */
        endpoint(0x81, 1, i == 3 ? 0 : i >= 16 ? 419 - i : 900, i == 5 ? 17 : 1);
    }
    CHECK(preview(RDCUCL_AC_MAX_TRANSFER) == RDCUCL_OK && plan.PacketBytes == 402);
    iface(7, 18, 2);
    frame.MaxFrameSize = 300;
    endpoint(0x81, 1, 302, 1);
    CHECK(preview(RDCUCL_AC_MAX_TRANSFER) == RDCUCL_OK && plan.PacketBytes == 402);
}

/* A compressed frame's size is a bound: an alternate the timing admits goes
   before a faster one it refuses, whichever comes first. An uncompressed
   frame's is its rate, and the alternate that carries it stays. */
static void compressed_choice(void)
{
    static const unsigned sizes[2][3] = {{0x0C00, 0x1400, 0x0400}, {0x1400, 0x0400, 0x0C00}};
    unsigned order, i;
    di.Config = cfg;
    di.Speed = RDCU_SPEED_HIGH;
    frame.Width = 640;
    frame.Height = 480;
    frame.MaxFrameSize = 614400UL;
    in.Interval = 200000;
    for (order = 0; order < 2; ++order) {
        len = 0;
        for (i = 0; i < 3; ++i) {
            iface(7, i + 1, 2);
            endpoint(0x81, 1, sizes[order][i], 1);
        }
        format.FourCC = WINUSB_FCC_MJPG;
        CHECK(preview(RDCUCL_AC_MAX_TRANSFER) == RDCUCL_OK && plan.PacketBytes == 2048);
        CHECK(plan.QueuedUs == 116000);
        format.FourCC = WINUSB_FCC_YUY2;
        CHECK(preview(RDCUCL_AC_MAX_TRANSFER) == RDCUCL_OK && plan.PacketBytes == 3072);
    }
    /* Two that carry it: the smaller one's queue is too short, 83 ms, and the
       other's, at 250 us, is not. */
    in.Interval = 550000;
    len = 0;
    iface(7, 1, 2);
    endpoint(0x81, 1, 0x1000 | 934, 1);
    iface(7, 2, 2);
    endpoint(0x81, 1, 0x1400, 2);
    CHECK(preview(RDCUCL_AC_MAX_TRANSFER) == RDCUCL_OK && plan.PacketBytes == 3072 && plan.EpInterval == 2);
}

/* Of two alternates of one size the core takes the first: the second's
   longer interval offers nothing. A size of its own is judged. */
static void first_of_a_size(void)
{
    di.Config = cfg;
    di.Speed = RDCU_SPEED_HIGH;
    format.FourCC = WINUSB_FCC_MJPG;
    frame.Width = 640;
    frame.Height = 480;
    frame.MaxFrameSize = 614400UL;
    in.Interval = 200000;
    len = 0;
    iface(7, 1, 2);
    endpoint(0x81, 1, 0x1400, 1);
    iface(7, 2, 2);
    endpoint(0x81, 1, 0x1400, 2);
    CHECK(preview(RDCUCL_AC_MAX_TRANSFER) == RDCUCL_OK && plan.PacketBytes == 3072);
    CHECK(plan.EpInterval == 1 && plan.QueuedUs == 76125);
    len = 0;
    iface(7, 1, 2);
    endpoint(0x81, 1, 0x1400, 1);
    iface(7, 2, 2);
    endpoint(0x81, 1, 0x13FF, 2);
    CHECK(preview(RDCUCL_AC_MAX_TRANSFER) == RDCUCL_OK && plan.PacketBytes == 3069);
    CHECK(plan.EpInterval == 2 && plan.QueuedUs == 120750);
}

/* The pinned core grants an xHCI pipe 1,024 packets at 125 us, 128 ms: the
   plan's 960 are not bounded, and of two alternates that carry the frame it
   takes the smaller, at 125 us. A short queue setting bounds EHCI's; the
   others have no such bound. */
static void granted_packets(void)
{
    unsigned i;
    di.Config = cfg;
    di.Speed = RDCU_SPEED_HIGH;
    format.FourCC = WINUSB_FCC_YUY2;
    frame.Width = 320;
    frame.Height = 240;
    frame.MaxFrameSize = 153600UL;
    in.Interval = 333333;
    for (i = 1; i < 3; ++i) {
        len = 0;
        iface(7, 1, 2);
        endpoint(0x81, 1, 1024, 1);
        if (i == 2) {
            iface(7, 2, 2);
            endpoint(0x81, 1, 0x0C00, 2);
        }
        preview_hc = RDCU_CAM_HC_EHCI;
        CHECK(preview(RDCUCL_AC_MAX_TRANSFER) == RDCUCL_OK && plan.PacketBytes == 1024 && plan.QueuedUs == 120000);
        preview_ms = 0;
        CHECK(preview(RDCUCL_AC_MAX_TRANSFER) == RDCUCL_OK && plan.QueuedUs == 16000UL);
        preview_hc = RDCU_CAM_HC_UHCI;
        CHECK(preview(RDCUCL_AC_MAX_TRANSFER) == RDCUCL_OK && plan.QueuedUs == 120000);
        preview_ms = 320;
        preview_hc = RDCU_CAM_HC_XHCI;
        CHECK(preview(RDCUCL_AC_MAX_TRANSFER) == RDCUCL_OK && plan.PacketBytes == 1024);
        CHECK(plan.QueuedUs == 120000UL);
        /* Without the setting xHCI has its own queue, whose bound the plan
           does not know. */
        preview_ms = 0;
        CHECK(preview(RDCUCL_AC_MAX_TRANSFER) == RDCUCL_OK && plan.QueuedUs == 120000UL);
        preview_ms = 320;
    }
    preview_hc = RDCU_CAM_HC_EHCI;
    /* The grant also says which alternate: EHCI's usual 128 packets are 16 ms
       at 125 us, too short, and 128 ms at 1 ms. */
    format.FourCC = WINUSB_FCC_MJPG;
    frame.Width = 640;
    frame.Height = 480;
    frame.MaxFrameSize = 614400UL;
    len = 0;
    iface(7, 1, 2);
    endpoint(0x81, 1, 1024, 1);
    iface(7, 2, 2);
    endpoint(0x81, 1, 0x1400, 4);
    preview_ms = 0;
    CHECK(preview(RDCUCL_AC_MAX_TRANSFER) == RDCUCL_OK && plan.PacketBytes == 3072 && plan.EpInterval == 4);
    preview_ms = 320;
    CHECK(preview(RDCUCL_AC_MAX_TRANSFER) == RDCUCL_OK && plan.PacketBytes == 1024 && plan.EpInterval == 1);
}

static RDCU_ISO_INFO iso_info;
static RDCUCL_STATUS info_status;
static struct rdcu_cam_run heap[2], pages[3];
static struct rdcu_cam_block blocks[RDCU_CAM_XFER_MAX + RDCU_CAM_BLOCKS];
static struct rdcu_cam_budget budget;
static unsigned calls;
static int negotiated_iso;
static unsigned hc = RDCU_CAM_HC_EHCI;
static ULONG queue_ms = 320;
static int pipe_token;
static ULONG last_run = 0x2000;

static RDCUCL_STATUS stream_info(RDCUCL_PIPE *pipe, RDCU_ISO_INFO *iso, ULONG *slots)
{
    CHECK(calls++ == 0);
    CHECK(pipe == plan.Pipe && (iso != NULL) == negotiated_iso && slots != NULL);
    if (iso) *iso = iso_info;
    *slots = 17;
    return info_status;
}

static void stream_bytes(ULONG bytes, ULONG transfers, ULONG packets, int sg,
                         ULONG *pipe, ULONG *table, ULONG *boundary)
{
    CHECK(calls++ == 3);
    CHECK(bytes == plan.TransferBytes && transfers == plan.Transfers);
    CHECK(packets == plan.Packets && sg == 1);
    *pipe = 207;
    *table = 499;
    *boundary = 65536;
}

static unsigned pool_runs(int is_pages, void *runs, unsigned capacity,
                          void (*put)(void *, unsigned, ULONG, ULONG))
{
    CHECK(calls++ == (unsigned)is_pages);
    CHECK(is_pages ? runs == pages && capacity == 3 : runs == heap && capacity == 2);
    put(runs, 0, 0x3000, 0x1000);
    if (is_pages) put(runs, 1, 0x5000, last_run);
    return is_pages ? 2 : 1;
}

static unsigned pool_entries(void)
{
    CHECK(calls++ == 2);
    return 73;
}

static RDCUCL_STATUS estimate(int negotiated)
{
    static const struct rdcu_cam_plan_ops ops = {
        stream_info, stream_bytes, pool_runs, pool_entries
    };
    static const struct rdcu_cam_plan_scratch scratch = {heap, pages, 2, 3, blocks};
    RDCUCL_STATUS rc;

    calls = 0;
    memset(&budget, 0, sizeof(budget));
    memset(blocks, 0, sizeof(blocks));
    rc = rdcu_cam_plan_budget(&ops, &scratch, &plan, negotiated, hc, queue_ms, &budget);
    CHECK(calls == (negotiated ? 1U : 4U));
    CHECK(budget.submit_us == 1000);
    return rc;
}

/* Products past 32 bits, either way. */
static void products(void)
{
    CHECK(rdcu_cam_product_above(0x10000UL, 0x10000UL, 1, 5));
    CHECK(!rdcu_cam_product_above(1, 5, 0x10000UL, 0x10000UL));
    CHECK(rdcu_cam_product_above(0x10001UL, 0x10000UL, 0x10000UL, 0x10000UL));
    CHECK(!rdcu_cam_product_above(0x10000UL, 0x10000UL, 0x10000UL, 0x10000UL));
}

static void budgets(void)
{
    unsigned i;
    static const unsigned transfers[] = {5, 6, 7, 6, 6};
    static const unsigned packets[] = {31, 32, 32, 33, 31};
    static const unsigned extra[] = {0, 0, 1, 1, 0};
    static const struct {
        unsigned hc;
        ULONG speed, interval, ms;
        ULONG first, second, usual;     /* heap bytes and pages, or an EHCI ring's packets, reserve and usual */
    } cores[] = {
        {RDCU_CAM_HC_UHCI, RDCU_SPEED_FULL, 1, 320, 8192, 0, 0}, {RDCU_CAM_HC_OHCI, RDCU_SPEED_FULL, 1, 320, 8192, 0, 0},
        {RDCU_CAM_HC_EHCI, RDCU_SPEED_FULL, 1, 320, 8192, 0, 0},
        {RDCU_CAM_HC_EHCI, RDCU_SPEED_HIGH, 1, 320, 2048, 50, 0},
        {RDCU_CAM_HC_EHCI, RDCU_SPEED_HIGH, 2, 320, 1288, 50, 0},
        {RDCU_CAM_HC_EHCI, RDCU_SPEED_HIGH, 2, 511, 2048, 50, 0},
        {RDCU_CAM_HC_EHCI, RDCU_SPEED_HIGH, 3, 320, 648, 50, 0},
        {RDCU_CAM_HC_EHCI, RDCU_SPEED_HIGH, 4, 320, 328, 50, 128},
        {RDCU_CAM_HC_EHCI, RDCU_SPEED_HIGH, 5, 320, 168, 50, 128},
        {RDCU_CAM_HC_EHCI, RDCU_SPEED_HIGH, 5, 321, 169, 50, 128},
        {RDCU_CAM_HC_EHCI, RDCU_SPEED_HIGH, 6, 320, 128, 0, 0},
        {RDCU_CAM_HC_EHCI, RDCU_SPEED_HIGH, 16, 1000, 128, 0, 0},
        {RDCU_CAM_HC_EHCI, RDCU_SPEED_HIGH, 17, 1000, 128, 0, 0},
        {RDCU_CAM_HC_EHCI, RDCU_SPEED_HIGH, 0, 251, 2016, 50, 0},
        {RDCU_CAM_HC_EHCI, RDCU_SPEED_HIGH, 1, 255, 2048, 50, 0},
        {RDCU_CAM_HC_EHCI, RDCU_SPEED_HIGH, 1, 15, 128, 0, 0},
        {RDCU_CAM_HC_EHCI, RDCU_SPEED_HIGH, 1, 16, 136, 50, 0},
        {RDCU_CAM_HC_EHCI, RDCU_SPEED_HIGH, 1, 0, 128, 0, 0},
        {RDCU_CAM_HC_XHCI, RDCU_SPEED_FULL, 1, 320, RDCU_CAM_XHCI_HEAP, 5, 0},
        {RDCU_CAM_HC_XHCI, RDCU_SPEED_HIGH, 1, 320, RDCU_CAM_XHCI_HEAP, 10, 0},
        {RDCU_CAM_HC_XHCI, RDCU_SPEED_HIGH, 2, 320, RDCU_CAM_XHCI_HEAP, 5, 0},
        {RDCU_CAM_HC_XHCI, RDCU_SPEED_SUPER, 4, 100, RDCU_CAM_XHCI_HEAP, 2, 0},
        {RDCU_CAM_HC_XHCI, RDCU_SPEED_SUPER, 1, 0, RDCU_CAM_XHCI_HEAP, 4, 0}
    };

    memset(&plan, 0, sizeof(plan));
    plan.Pipe = (RDCUCL_PIPE *)&pipe_token;
    plan.Iso = negotiated_iso = 1;
    plan.Transfers = 6;
    plan.Packets = 32;
    plan.PacketBytes = 1000;
    plan.TransferBytes = 32000;
    info_status = RDCUCL_E_NOT_SUPPLIED;
    CHECK(estimate(1) == RDCUCL_E_NOBW);
    info_status = RDCUCL_E_GONE;
    CHECK(estimate(1) == RDCUCL_E_GONE);
    info_status = RDCUCL_OK;
    iso_info.IntervalUframes = 2;
    iso_info.Lead = 3;
    CHECK(estimate(1) == RDCUCL_OK);
    CHECK(budget.lead_us == 3000 && !budget.queued_us && !budget.max_packets);
    iso_info.MaxPackets = 193;
    CHECK(estimate(1) == RDCUCL_OK && budget.queued_us == 48000);
    CHECK(budget.max_packets == 193);
    CHECK(budget.reserved_transfers == 17 && !budget.extra && !budget.heap);

    iso_info.MaxPackets = 31;
    CHECK(estimate(1) == RDCUCL_OK && budget.queued_us == 7750);
    iso_info.MaxPackets = 32;
    CHECK(estimate(1) == RDCUCL_OK && budget.queued_us == 8000);
    iso_info.MaxPackets = 33;
    iso_info.MaxPacketBytes = 999;
    CHECK(estimate(1) == RDCUCL_E_NOBW);
    iso_info.MaxPacketBytes = 1000;
    CHECK(estimate(1) == RDCUCL_OK);
    iso_info.MaxPacketBytes = 1001;
    iso_info.IntervalUframes = 0;
    CHECK(estimate(1) == RDCUCL_E_NOBW);
    iso_info.IntervalUframes = 1;
    CHECK(estimate(1) == RDCUCL_OK && budget.queued_us == 4125);
    plan.Transfers = 0;
    CHECK(estimate(1) == RDCUCL_E_NOBW);
    plan.Transfers = 1;
    CHECK(estimate(1) == RDCUCL_OK && budget.queued_us == 4000);
    iso_info.Lead = 4294967UL;
    CHECK(estimate(1) == RDCUCL_OK && budget.lead_us == 4294967000UL);
    ++iso_info.Lead;
    CHECK(estimate(1) == RDCUCL_E_NOBW);
    iso_info.Lead = 0;
    iso_info.IntervalUframes = 1073741UL;
    CHECK(estimate(1) == RDCUCL_OK && budget.queued_us == 4294964000UL);
    ++iso_info.IntervalUframes;
    CHECK(estimate(1) == RDCUCL_OK && budget.queued_us == 0xFFFFFFFFUL);
    plan.Iso = negotiated_iso = 0;
    CHECK(estimate(1) == RDCUCL_OK && budget.reserved_transfers == 17);
    CHECK(budget.lead_us == 4000 && !budget.queued_us);

    plan.Speed = RDCU_SPEED_HIGH;
    for (i = 0; i < sizeof(extra) / sizeof(extra[0]); ++i) {
        unsigned j, n;
        plan.Transfers = transfers[i];
        plan.Packets = packets[i];
        CHECK(estimate(0) == RDCUCL_OK);
        CHECK(budget.lead_us == 4000);
        CHECK(budget.heap == heap && budget.heap_count == 1);
        CHECK(heap[0].base == 0x3000 && heap[0].bytes == 0x1000);
        CHECK(budget.pages == pages && budget.page_count == 2 && budget.page_capacity == 3);
        CHECK(pages[1].base == 0x5000 && pages[1].bytes == 0x2000);
        CHECK(budget.entries == 73);
        CHECK(budget.extra == blocks);
        n = 3 + transfers[i];
        CHECK(budget.extra_count == n + 1 + extra[i]);
        CHECK(budget.request_bytes == 192 && !budget.list_bytes);
        /* EHCI opens a bulk pipe after the adapter's own blocks. */
        CHECK(blocks[0].kind == RDCU_CAM_HEAP && blocks[0].bytes == 207);
        CHECK(blocks[1].kind == RDCU_CAM_HEAP && blocks[1].bytes == 499);
        CHECK(blocks[n - 1].kind == RDCU_CAM_HEAP && blocks[n - 1].bytes == 192);
        CHECK(blocks[n].kind == RDCU_CAM_HEAP && blocks[n].bytes == 8192);
        for (j = 2; j < n - 1; ++j) {
            CHECK(blocks[j].kind == RDCU_CAM_DMA && blocks[j].bytes == 32000);
            CHECK(blocks[j].align == 4096 && blocks[j].boundary == 65536);
        }
        if (extra[i]) {
            CHECK(blocks[n + 1].kind == RDCU_CAM_CLASS);
            CHECK(blocks[n + 1].bytes == transfers[i] *
                  (128UL + packets[i] * sizeof(RDCUCL_ISO_PACKET)));
        }
    }

    /* xHCI made a bulk pipe at the configuration. */
    hc = RDCU_CAM_HC_XHCI;
    CHECK(estimate(0) == RDCUCL_OK && budget.request_bytes == 192 && !budget.list_bytes);
    CHECK(budget.extra_count == 2 + plan.Transfers && blocks[0].bytes == 207 && blocks[1].bytes == 499);

    /* The controller core's own blocks for an isochronous pipe, ahead of the
       adapter's: each EHCI and xHCI ring by the interval and the setting. */
    plan.Iso = 1;
    plan.Transfers = 7;
    plan.Packets = 32;
    for (i = 0; i < sizeof(cores) / sizeof(cores[0]); ++i) {
        unsigned n, ring;
        hc = cores[i].hc;
        plan.Speed = cores[i].speed;
        plan.EpInterval = cores[i].interval;
        queue_ms = cores[i].ms;
        ring = hc == RDCU_CAM_HC_EHCI && plan.Speed == RDCU_SPEED_HIGH;
        n = hc == RDCU_CAM_HC_XHCI ? 2 : 1;
        CHECK(estimate(0) == RDCUCL_OK && !budget.pool_short);
        CHECK(budget.extra_count == n + 2 + 7 + (hc != RDCU_CAM_HC_XHCI) + 1);
        CHECK(blocks[0].bytes == cores[i].first);
        if (ring)
            CHECK(blocks[0].kind == RDCU_CAM_RING && blocks[0].align == cores[i].second &&
                  blocks[0].boundary == cores[i].usual);
        else {
            CHECK(blocks[0].kind == RDCU_CAM_HEAP);
            if (hc == RDCU_CAM_HC_XHCI) {
                CHECK(blocks[1].kind == RDCU_CAM_DMA && blocks[1].bytes == cores[i].second * 4096);
                CHECK(blocks[1].align == 4096 && blocks[1].boundary == 65536UL);
            }
        }
        CHECK(blocks[n].bytes == 207 && blocks[n + 1].bytes == 499);
        if (hc == RDCU_CAM_HC_XHCI)
            CHECK(budget.request_bytes == 192 && !budget.list_bytes);
        else
            CHECK(blocks[n + 9].kind == RDCU_CAM_HEAP && blocks[n + 9].bytes == 192 &&
                  budget.request_bytes == 192 && budget.list_bytes == 32 * 12);
        CHECK(blocks[budget.extra_count - 1].kind == RDCU_CAM_CLASS);
    }
    /* A pipe that got the usual queue where the setting asks more: the pool. */
    negotiated_iso = 1;
    iso_info.IntervalUframes = 1;
    iso_info.Lead = 4;
    iso_info.MaxPacketBytes = 0;
    queue_ms = 320;
    plan.Speed = RDCU_SPEED_HIGH;
    plan.EpInterval = 1;
    hc = RDCU_CAM_HC_EHCI;
    iso_info.MaxPackets = 128;
    CHECK(estimate(1) == RDCUCL_OK && budget.pool_short);
    iso_info.MaxPackets = 129;
    CHECK(estimate(1) == RDCUCL_OK && !budget.pool_short);
    iso_info.MaxPackets = 128;
    queue_ms = 0;
    CHECK(estimate(1) == RDCUCL_OK && !budget.pool_short);
    queue_ms = 320;
    plan.Speed = RDCU_SPEED_FULL;
    CHECK(estimate(1) == RDCUCL_OK && !budget.pool_short);
    plan.Speed = RDCU_SPEED_HIGH;
    /* xHCI has more reasons than the pool (rdcucamg.c). */
    hc = RDCU_CAM_HC_XHCI;
    CHECK(estimate(1) == RDCUCL_OK && !budget.pool_short);
}

int main(void)
{
    claims();
    mirrors();
    previews();
    endpoints();
    frame_sizes();
    modes();
    kept_alternates();
    compressed_choice();
    first_of_a_size();
    granted_packets();
    target_fits();
    products();
    budgets();
    printf("camprmod: %u checks, %u failures\n", checks, failures);
    return failures != 0;
}
