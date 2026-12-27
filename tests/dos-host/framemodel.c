/* framemodel.c - the DOS test image's frame reader and comparison.
   Written new in rdc-usb-dos (design record 0002, section 4.47.10). */
#include <stdio.h>
#include <string.h>
#include "rdcuhost.h"
#include "rdcucpu.h"
#include "rdcutest.h"
#include "rdcuhcc.h"

struct RdcuHost rdcu_hcc[RDCU_HCC_MAX];
u32 rdcu_hcc_n = 1, rdcu_have_tsc, rdcu_hcc_fenced;
static u32 mmio[128], before_ms, after_ms, clock_reads, port_reads;
static u16 uhci_cmd, uhci_status, uhci_raw;
static char line[256], last[256];
static unsigned checks, failures, logs;

#define CHECK(c) do { ++checks; if (!(c)) { ++failures; \
    printf("FAILED at line %u: %s\n", (unsigned)__LINE__, #c); } } while (0)

u32 rdcu_ms(void)
{
    return clock_reads++ == 0 ? before_ms : after_ms;
}

static u16 frame_inw(u16 port)
{
    ++port_reads;
    switch (port) {
    case 0xA000: return uhci_cmd;
    case 0xA002: return uhci_status;
    case 0xA006: return uhci_raw;
    }
    return 0xFFFF;
}

void rdcu_log(const char *s)
{
    strcat(line, s);
    if (strchr(s, '\n')) {
        strcpy(last, line);
        line[0] = 0;
        ++logs;
    }
}

void rdcu_logu(u32 v)
{
    char s[16];
    sprintf(s, "%lu", v);
    rdcu_log(s);
}

void rdcu_logx(u32 v)
{
    char s[16];
    sprintf(s, "%lX", v);
    rdcu_log(s);
}

#define inw frame_inw
#include <rdcufrm.c>
#undef inw

static struct RdcuHost *const hc = &rdcu_hcc[0];

static void init(u32 type)
{
    memset(hc, 0, sizeof(*hc));
    memset(mmio, 0, sizeof(mmio));
    hc->type = type;
    hc->state = HCC_STARTED;
    hc->bdf = 0x105;
    hc->bar = 0xA000;
    hc->regs = mmio;
    hc->bar_len = sizeof(mmio);
    uhci_cmd = 1;
    uhci_status = 0;
    mmio[0x04 / 4] = 0x80;          /* OHCI USBOPERATIONAL */
    mmio[0] = 0x01000040;           /* CAPLENGTH = 40h */
    mmio[0x18 / 4] = 0xBB;          /* xHCI RTSOFF = A0h, with reserved bits set */
    mmio[0x40 / 4] = 1;             /* EHCI/xHCI Run/Stop */
    logs = 0;
    last[0] = 0;
    rdcu_hcc_fenced = 0;
    rdcu_have_tsc = 1;
    rdcu_frame_reset(hc);
}

static void sample(u32 ms, u32 raw, u32 skew)
{
    before_ms = ms;
    after_ms = ms + skew;
    clock_reads = port_reads = 0;
    uhci_raw = (u16)raw;
    mmio[0x3C / 4] = raw;
    mmio[0x4C / 4] = raw;
    mmio[0xA0 / 4] = raw;
    rdcu_frame_poll();
}

static int has(const char *s)
{
    return strstr(last, s) != NULL;
}

int main(void)
{
    static const u32 masks[] = { 0x7FF, 0xFFFF, 0x3FFF, 0x3FFF };
    static const char *const names[] = { "UHCI", "OHCI", "EHCI", "xHCI" };
    u32 type, step, i;
    for (type = HCC_UHCI; type <= HCC_XHCI; ++type) {
        init(type);
        step = type < HCC_EHCI ? 1 : 8;
        sample(30, masks[type] - 1, 0);
        sample(129, (99 * step - 2) | (masks[type] + 1), 0);
        CHECK(logs == 0);
        sample(130, (100 * step - 2) | (masks[type] + 1), 0);
        CHECK(logs == 1 && has("pass") && has("100000") && has(names[type]));
        CHECK(has("105") && has("TSC") && has("compared 1"));

        init(type);
        sample(0, 0, 0);
        sample(100, 100 * step + (masks[type] + 1) / 2, 0);
        CHECK(logs == 1 && has("inconclusive"));
    }

    init(HCC_UHCI);
    rdcu_have_tsc = 0;
    sample(0xFFFFFF00UL, 0, 0);
    sample(0xFFFFFFFAUL, 250, 0);
    CHECK(logs == 1 && has("pass") && has("PIT") && has("250000"));
    sample(94, 350, 0);
    CHECK(logs == 1);
    init(HCC_UHCI);
    sample(0xFFFFFFF0UL, 0, 0);
    sample(84, 100, 0);
    CHECK(logs == 1 && has("pass"));

    init(HCC_UHCI);
    sample(0, 0, 0);
    sample(251, 250, 0);
    CHECK(logs == 1 && has("inconclusive") && has("skipped 1"));
    sample(351, 350, 0);
    CHECK(logs == 2 && has("pass") && has("compared 1"));
    init(HCC_UHCI);
    sample(0, 0, 0);
    sample(250, 251, 0);
    CHECK(logs == 1 && has("inconclusive"));

    init(HCC_UHCI);
    sample(0, 0, 0);
    sample(100, 96, 0);
    CHECK(logs == 1 && has("pass") && has("96000"));
    sample(196, 196, 0);
    CHECK(logs == 1);
    sample(296, 291, 0);
    CHECK(logs == 2 && has("mismatch") && has("95000"));
    sample(391, 391, 0);
    CHECK(logs == 2);
    rdcu_frame_reset(hc);
    sample(400, 0, 0);
    sample(495, 100, 0);
    CHECK(logs == 3 && has("mismatch") && has("compared 1"));

    init(HCC_UHCI);
    sample(0, 0, 0);
    sample(96, 100, 0);
    CHECK(logs == 1 && has("pass") && has("host ms 96, counter us 100000"));
    for (type = HCC_UHCI; type <= HCC_XHCI; ++type) {
        init(type);
        step = type < HCC_EHCI ? 1 : 8;
        sample(10, 0, 0);
        sample(10, 100 * step, 0);
        CHECK(logs == 1 && has("mismatch") && has("host ms 0"));
    }

    for (type = HCC_UHCI; type < HCC_XHCI; ++type) {
        init(type);
        step = type < HCC_EHCI ? 1 : 8;
        sample(0, 0, 0);
        sample(100, 0, 0);
        CHECK(logs == 1 && has("mismatch") && has("counter us 0"));

        init(type);
        sample(0, 0, 0);
        sample(100, 95 * step, 0);
        CHECK(logs == 1 && has("mismatch") && has("counter us 95000"));
    }

    init(HCC_XHCI);
    sample(0, 25, 0);
    sample(4, 25, 0);
    CHECK(logs == 0 && frames[0].skipped == 0);
    sample(55, 25, 0);
    CHECK(logs == 1 && has("inconclusive") && has("compared 0") &&
          has("host ms 55, counter us 0") && has("skipped 1"));
    sample(110, 465, 0);
    CHECK(logs == 1 && frames[0].compared == 0 && frames[0].skipped == 1);
    sample(155, 825, 0);
    CHECK(logs == 2 && has("pass") && has("compared 1") && has("skipped 1"));
    sample(255, 1665, 0);
    CHECK(logs == 3 && has("mismatch") && has("counter us 105000"));
    sample(355, 2505, 0);
    CHECK(logs == 3 && frames[0].mismatch && frames[0].compared == 3);

    init(HCC_XHCI);
    sample(0, 0, 0);
    sample(55, 400, 0);
    CHECK(logs == 1 && has("inconclusive") && has("host ms 55, counter us 50000"));
    sample(165, 840, 0);
    sample(265, 840, 0);
    CHECK(logs == 1 && frames[0].compared == 0 && frames[0].skipped == 3);
    CHECK(!frames[0].mismatch);
    sample(365, 1608, 0);
    CHECK(logs == 2 && has("pass") && has("counter us 96000") && has("skipped 3"));
    sample(465, 2448, 0);
    CHECK(logs == 3 && has("mismatch") && has("counter us 105000"));

    init(HCC_XHCI);
    sample(0, 0, 0);
    sample(100, 800, 2);
    CHECK(logs == 1 && has("unavailable"));
    sample(110, 880, 0);
    sample(120, 880, 0);
    CHECK(logs == 2 && has("inconclusive") && has("skipped 2"));
    sample(130, 880, 0);
    CHECK(logs == 2 && frames[0].skipped == 3 && !frames[0].mismatch);
    rdcu_frame_reset(hc);
    sample(140, 880, 0);
    sample(150, 880, 0);
    CHECK(logs == 3 && has("inconclusive") && has("skipped 1"));

    init(HCC_UHCI);
    sample(0, 0, 0);
    sample(100, 100, 2);
    CHECK(logs == 1 && has("unavailable") && has("skipped 1"));
    sample(110, 110, 0);
    sample(150, 0xFFFF, 0);
    CHECK(logs == 1);
    sample(200, 200, 1);
    sample(299, 299, 0);
    CHECK(logs == 1);
    sample(300, 300, 1);
    CHECK(logs == 2 && has("pass") && has("skipped 2"));
    init(HCC_UHCI);
    sample(0xFFFFFFFFUL, 0, 1);
    sample(99, 100, 0);
    CHECK(logs == 1 && has("pass"));

    init(HCC_OHCI);
    sample(0, 0, 0);
    hc->cancel = RDCU_CANCEL_GONE;
    hc->regs = NULL;
    sample(100, 100, 0);
    CHECK(clock_reads == 0 && has("unavailable"));
    hc->regs = mmio;
    hc->cancel = RDCU_CANCEL_NONE;
    sample(150, 150, 0);
    CHECK(logs == 1);
    sample(250, 250, 0);
    CHECK(logs == 2 && has("pass"));
    init(HCC_UHCI);
    sample(0, 0, 0);
    hc->state = HCC_STOPPED;
    sample(100, 100, 0);
    CHECK(port_reads == 0 && clock_reads == 0);
    hc->state = HCC_STARTED;
    hc->failed = 1;
    sample(100, 100, 0);
    CHECK(port_reads == 0);
    hc->failed = 0;
    rdcu_hcc_fenced = 1;
    sample(100, 100, 0);
    CHECK(port_reads == 0);

    init(HCC_UHCI);
    sample(0, 0, 0);
    uhci_status = 0x20;
    sample(100, 100, 0);
    CHECK(has("unavailable"));
    init(HCC_OHCI);
    sample(0, 0, 0);
    mmio[0x04 / 4] = 0xC0;
    sample(100, 100, 0);
    CHECK(has("unavailable"));
    init(HCC_EHCI);
    sample(0, 0, 0);
    mmio[0x44 / 4] = 0x1000;
    sample(100, 800, 0);
    CHECK(has("unavailable"));
    init(HCC_XHCI);
    sample(0, 0, 0);
    mmio[0x44 / 4] = 1;
    sample(100, 800, 0);
    CHECK(has("unavailable"));
    init(HCC_XHCI);
    sample(0, 0, 0);
    mmio[0x18 / 4] = 0xFFFFFFE0UL;
    sample(100, 800, 0);
    CHECK(has("unavailable"));

    init(HCC_UHCI);
    sample(0, 0, 0);
    rdcu_frame_reset(hc);
    sample(120, 120, 0);
    CHECK(logs == 0);
    for (i = 1; i < 32; ++i) sample(120 + 100 * i, (120 + 100 * i) & 0x7FF, 0);
    CHECK(logs == 1 && has("pass"));
    sample(3320, 3320 & 0x7FF, 0);
    CHECK(logs == 2 && has("summary") && has("compared 32"));

    printf("framemodel: %u checks, %u failures\n", checks, failures);
    return failures != 0;
}
