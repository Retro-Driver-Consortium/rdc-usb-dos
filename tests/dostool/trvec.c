/*
 * trvec.c - rdc-usb-windows' host vectors of the descriptor decoders, run against
 * src/dostools/rdcudesc.c by the DOS tool's host test (design record 0012, sections 2.2
 * and 11): the checks of test_device_config, test_bos_hub_string and test_desc_lengths
 * that call tr_dec_device, tr_dec_config, tr_dec_bos and tr_class_name. From
 * rdc-usb-windows' tests/host/test_tr.c (commit 40662f9), which is xHCI98 3.6.0.0's
 * test/test_tr.c (commit 044021d), its lines placed by scripts/arrival/tree-ranges.json;
 * the checks of the functions not taken (tr_config_power, tr_bos_ssp_text, tr_dec_hub,
 * tr_dec_string) left out. Test code, not a driver of this project.
 */

#include <stdio.h>
#include <string.h>
#include <stddef.h>
#include "rdcudesc.h"
#include "tthar.h"

static char big[16384];

static int has(const char *hay, const char *needle)
{
    return strstr(hay, needle) != NULL;
}

/* ---- descriptors ----------------------------------------------------------- */

static const unsigned char devDesc[18] = {
    0x12, 0x01, 0x00, 0x02, 0x00, 0x00, 0x00, 0x40, 0x5E, 0x04, 0x8E, 0x02,
    0x00, 0x01, 0x01, 0x02, 0x03, 0x01
};

static const unsigned char cfgDesc[48] = {
    /* configuration: 48 bytes, 2 interfaces, bus-powered, remote wakeup */
    0x09, 0x02, 0x30, 0x00, 0x02, 0x01, 0x00, 0xA0, 0x32,
    /* IAD: interfaces 0..1, Video */
    0x08, 0x0B, 0x00, 0x02, 0x0E, 0x03, 0x00, 0x00,
    /* interface 0: HID, one endpoint */
    0x09, 0x04, 0x00, 0x00, 0x01, 0x03, 0x01, 0x02, 0x00,
    /* HID 1.11, report descriptor 63 bytes */
    0x09, 0x21, 0x11, 0x01, 0x00, 0x01, 0x22, 0x3F, 0x00,
    /* endpoint IN 1, interrupt, 8 bytes, interval 10 */
    0x07, 0x05, 0x81, 0x03, 0x08, 0x00, 0x0A,
    /* SuperSpeed companion */
    0x06, 0x30, 0x00, 0x00, 0x08, 0x00
};

static void test_device_config(void)
{
    unsigned char d[64];
    TR_TEXT t;

    tr_text_init(&t, big, sizeof(big));
    tr_dec_device(&t, devDesc, sizeof(devDesc));
    CHECK(has(big, "Device descriptor\r\n"), "device: title");
    CHECK(has(big, "  bcdUSB               2.00\r\n"), "device: bcdUSB");
    CHECK(has(big, "bDeviceClass         0x00 (defined per interface)"),
          "device: class");
    CHECK(has(big, "bMaxPacketSize0      64"), "device: packet size");
    CHECK(has(big, "idVendor             0x045E"), "device: vendor");
    CHECK(has(big, "idProduct            0x028E"), "device: product");
    CHECK(has(big, "bcdDevice            1.00"), "device: bcdDevice");
    CHECK(has(big, "iSerialNumber        3"), "device: serial index");
    CHECK(has(big, "  0000: 12 01 00 02"), "device: bytes listed");
    CHECK(has(big, "  0010: 03 01\r\n"), "device: last bytes listed");
    CHECK(t.Overflow == 0, "device: no overflow");

    tr_text_init(&t, big, sizeof(big));
    tr_dec_device(&t, devDesc, 10);
    CHECK(has(big, "(short or not a device descriptor)"), "device: short");
    CHECK(has(big, "  0000: 12 01 00 02 00 00 00 40 5E 04\r\n"),
          "device: short still listed");

    tr_text_init(&t, big, sizeof(big));
    tr_dec_config(&t, cfgDesc, sizeof(cfgDesc));
    CHECK(has(big, "Configuration descriptor\r\n"), "config: title");
    CHECK(has(big, "wTotalLength         48"), "config: total");
    CHECK(has(big, "bNumInterfaces       2"), "config: interfaces");
    CHECK(has(big, "0xA0 (bus-powered, remote wakeup)"), "config: attributes");
    CHECK(has(big, "bMaxPower            50 (units"), "config: power");
    CHECK(has(big, "Interface association descriptor"), "config: IAD");
    CHECK(has(big, "bFunctionClass       0x0E (Video)"), "config: IAD class");
    CHECK(has(big, "Interface descriptor"), "config: interface");
    CHECK(has(big, "bInterfaceClass      0x03 (Human Interface Device)"),
          "config: interface class");
    CHECK(has(big, "HID descriptor"), "config: HID");
    CHECK(has(big, "bcdHID               1.11"), "config: bcdHID");
    CHECK(has(big, "report descriptor    0x22, 63 bytes"), "config: report");
    CHECK(has(big, "Endpoint descriptor"), "config: endpoint");
    CHECK(has(big, "bEndpointAddress     0x81 (IN 1)"), "config: endpoint address");
    CHECK(has(big, "0x03 (Interrupt)"), "config: endpoint type");
    CHECK(has(big, "wMaxPacketSize       0x0008 (8 bytes)"), "config: packet");
    CHECK(has(big, "SuperSpeed endpoint companion descriptor"),
          "config: SS companion");
    CHECK(has(big, "wBytesPerInterval    8"), "config: bytes per interval");
    CHECK(!has(big, "Malformed"), "config: nothing malformed");
    CHECK(!has(big, "only"), "config: not truncated");
    CHECK(has(big, "  0000: 06 30 00 00 08 00\r\n"), "config: last bytes listed");

    tr_text_init(&t, big, sizeof(big));
    tr_dec_config(&t, cfgDesc, 30);
    CHECK(has(big, "(wTotalLength 48, only 30 bytes read)"), "config: truncated");
    CHECK(has(big, "Interface descriptor"), "config: truncated still decodes");
    CHECK(has(big, "Malformed descriptor at offset 26 (length 9)"),
          "config: truncated at the HID descriptor");
    CHECK(!has(big, "Endpoint descriptor"), "config: nothing past the cut");

    memcpy(d, cfgDesc, 9);
    d[2] = 11;
    d[9] = 0;
    d[10] = 5;
    tr_text_init(&t, big, sizeof(big));
    tr_dec_config(&t, d, 11);
    CHECK(has(big, "Malformed descriptor at offset 9 (length 0)"),
          "config: length 0");

    memcpy(d, cfgDesc, 9);
    d[2] = 20;
    d[9] = 0x20;
    d[10] = 0x04;
    tr_text_init(&t, big, sizeof(big));
    tr_dec_config(&t, d, 20);
    CHECK(has(big, "Malformed descriptor at offset 9 (length 32)"),
          "config: length past the end");

    memcpy(d, cfgDesc, 9);
    d[2] = 13;
    d[9] = 4;
    d[10] = 0x05;
    d[11] = 0x81;
    d[12] = 0x03;
    tr_text_init(&t, big, sizeof(big));
    tr_dec_config(&t, d, 13);
    CHECK(has(big, "Descriptor of type 0x05, too short (4 bytes)"),
          "config: a short endpoint");

    tr_text_init(&t, big, sizeof(big));
    tr_dec_config(&t, cfgDesc, 5);
    CHECK(has(big, "Configuration descriptor: short or malformed"),
          "config: short");
    tr_text_init(&t, big, sizeof(big));
    tr_dec_config(&t, devDesc, 18);
    CHECK(has(big, "Configuration descriptor: short or malformed"),
          "config: not a configuration");

    CHECK(strcmp(tr_class_name(0x08), "Mass Storage") == 0, "class name");
    CHECK(strcmp(tr_class_name(0x42), "class not known") == 0, "class unknown");
}

static const unsigned char bosDesc[42] = {
    /* BOS: 42 bytes, 3 capabilities */
    0x05, 0x0F, 0x2A, 0x00, 0x03,
    /* USB 2.0 extension: LPM */
    0x07, 0x10, 0x02, 0x02, 0x00, 0x00, 0x00,
    /* SuperSpeed: full, high, 5 Gbit/s */
    0x0A, 0x10, 0x03, 0x00, 0x0E, 0x00, 0x01, 0x0A, 0xFF, 0x07,
    /* SuperSpeedPlus: two attributes, one rx and one tx lane */
    0x14, 0x10, 0x0A, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x11, 0x00, 0x00,
    0x30, 0x40, 0x0A, 0x00,
    0xB0, 0x40, 0x0A, 0x00
};

static void test_bos_hub_string(void)
{
    unsigned char d[64];
    TR_TEXT t;

    tr_text_init(&t, big, sizeof(big));
    tr_dec_bos(&t, bosDesc, sizeof(bosDesc));
    CHECK(has(big, "BOS descriptor\r\n"), "BOS: title");
    CHECK(has(big, "wTotalLength         42"), "BOS: total");
    CHECK(has(big, "bNumDeviceCaps       3"), "BOS: caps");
    CHECK(has(big, "USB 2.0 extension capability"), "BOS: USB 2.0 ext");
    CHECK(has(big, "0x00000002 (LPM)"), "BOS: LPM");
    CHECK(has(big, "SuperSpeed capability"), "BOS: SuperSpeed");
    CHECK(has(big, "0x000E (full high 5 Gbit/s)"), "BOS: speeds");
    CHECK(has(big, "bU1DevExitLat        10 us"), "BOS: U1");
    CHECK(has(big, "wU2DevExitLat        2047 us"), "BOS: U2");
    CHECK(has(big, "SuperSpeedPlus capability"), "BOS: SSP");
    CHECK(has(big, "(2 sublink speed attributes)"), "BOS: SSP count");
    CHECK(has(big, "(minimum id 0, rx lanes 1, tx lanes 1)"), "BOS: SSP lanes");
    CHECK(has(big, "sublink speed id 0: 10 Gbit/s, symmetric, SuperSpeedPlus"),
          "BOS: SSP rx attribute");
    CHECK(has(big, "sublink speed id 0: 10 Gbit/s, symmetric (transmit), "
                   "SuperSpeedPlus"), "BOS: SSP tx attribute");
    CHECK(!has(big, "Malformed"), "BOS: nothing malformed");
    CHECK(!has(big, "cut short"), "BOS: attributes whole");

    memcpy(d, bosDesc, sizeof(bosDesc));
    d[26] = 0x02;                       /* three attributes, two present */
    tr_text_init(&t, big, sizeof(big));
    tr_dec_bos(&t, d, sizeof(bosDesc));
    CHECK(has(big, "(3 sublink speed attributes)"), "BOS: claimed count");
    CHECK(has(big, "(attributes cut short)"), "BOS: attributes cut short");

    memcpy(d, bosDesc, 12);
    d[2] = 15;
    d[12] = 0;
    d[13] = 0x10;
    d[14] = 0x03;
    tr_text_init(&t, big, sizeof(big));
    tr_dec_bos(&t, d, 15);
    CHECK(has(big, "Malformed capability at offset 12 (length 0)"),
          "BOS: length 0");
    CHECK(has(big, "USB 2.0 extension capability"), "BOS: before the fault");

    memcpy(d, bosDesc, sizeof(bosDesc));
    tr_text_init(&t, big, sizeof(big));
    tr_dec_bos(&t, d, 30);
    CHECK(has(big, "(only 30 bytes read)"), "BOS: truncated");
    CHECK(has(big, "Malformed capability at offset 22 (length 20)"),
          "BOS: truncated SSP");

    tr_text_init(&t, big, sizeof(big));
    tr_dec_bos(&t, bosDesc, 3);
    CHECK(has(big, "BOS descriptor: short or malformed"), "BOS: short");
    tr_text_init(&t, big, sizeof(big));
    tr_dec_bos(&t, devDesc, 18);
    CHECK(has(big, "BOS descriptor: short or malformed"), "BOS: wrong type");
}

/* A descriptor whose own length claims more than the bytes read: refused, never
 * dumped past the buffer. */
static void test_desc_lengths(void)
{
    static const unsigned char bos[5] = { 255, 15, 5, 0, 0 };
    static const unsigned char cfg[9] = { 200, 2, 9, 0, 1, 1, 0, 0x80, 50 };
    char buf[2048];
    TR_TEXT t;

    tr_text_init(&t, buf, sizeof(buf));
    tr_dec_bos(&t, bos, sizeof(bos));
    CHECK(has(buf, "short or malformed"), "BOS bLength 255 of 5 bytes refused");
    tr_text_init(&t, buf, sizeof(buf));
    tr_dec_config(&t, cfg, sizeof(cfg));
    CHECK(has(buf, "short or malformed"), "config bLength 200 of 9 bytes refused");
    {
        static const unsigned char dev255[18] = {
            255, 1, 0, 2, 0, 0, 0, 64, 0x81, 0x07, 0x81, 0x55, 0, 1, 1, 2, 3, 1
        };
        tr_text_init(&t, buf, sizeof(buf));
        tr_dec_device(&t, dev255, sizeof(dev255));
        CHECK(has(buf, "short or not a device descriptor"),
              "device bLength 255 of 18 bytes refused");
    }
}

/* the vectors run, their checks counted by tthar.h's harness */
void trvec_run(void)
{
    test_device_config();
    test_bos_hub_string();
    test_desc_lengths();
}
