/* rdcufrm.c - DOS test image's controller clock comparison.
   Written new in rdc-usb-dos (design record 0002, section 4.47.10). */
#ifdef RDCU_TEST_BUILD

#include "rdcuhost.h"
#include "rdcucpu.h"
#include "rdcutest.h"
#include "rdcuhcc.h"

#define FRAME_UNREADABLE 0xFFFFFFFFUL
#define FRAME_MIN_US    100000UL
#define FRAME_MAX_US    250000UL
#define FRAME_LIMIT_US    4000UL

static const struct {
    const char *name;
    u32 mask, unit_us;
} counters[] = {
    { "UHCI", 0x07FF, 1000 },
    { "OHCI", 0xFFFF, 1000 },
    { "EHCI", 0x3FFF,  125 },
    { "xHCI", 0x3FFF,  125 }
};

static struct frame_sample {
    u32 valid, ms, raw;
    u32 compared, skipped, inconclusive, mismatch;
} frames[RDCU_HCC_MAX];

static u32 frame_mmio(const struct RdcuHost *h, u32 offset)
{
    if (!h->regs || offset >= h->bar_len || h->bar_len - offset < 4 || (offset & 3))
        return FRAME_UNREADABLE;
    return *(const volatile u32 *)((const volatile u8 *)h->regs + offset);
}

static u32 frame_raw(const struct RdcuHost *h)
{
    u32 caps, op, cmd, status, runtime;
    switch (h->type) {
    case HCC_UHCI:
        /* UHCI 1.1, design guide 2.1.1, 2.1.2 and 2.1.4. */
        cmd = inw((u16)h->bar);
        if (cmd == 0xFFFF || !(cmd & 1) || (inw((u16)(h->bar + 2)) & 0x20))
            return FRAME_UNREADABLE;
        status = inw((u16)(h->bar + 6));
        return status == 0xFFFF ? FRAME_UNREADABLE : status;
    case HCC_OHCI:
        /* OpenHCI 1.0a, 7.1.2 and 7.3.3. */
        if ((frame_mmio(h, 0x04) & 0xC0) != 0x80) return FRAME_UNREADABLE;
        return frame_mmio(h, 0x3C);
    case HCC_EHCI:
    case HCC_XHCI:
        /* EHCI 1.0, 2.2.1 and 2.3.1-2.3.4. xHCI 1.2, 5.3.1, 5.3.8,
           5.4.1, 5.4.2 and 5.5.1. */
        caps = frame_mmio(h, 0);
        op = caps & 0xFF;
        if (caps == FRAME_UNREADABLE || op < (h->type == HCC_EHCI ? 0x10u : 0x20u))
            return FRAME_UNREADABLE;
        cmd = frame_mmio(h, op);
        status = frame_mmio(h, op + 4);
        if (cmd == FRAME_UNREADABLE || !(cmd & 1) ||
            (status & (h->type == HCC_EHCI ? 0x1000u : 1u)))
            return FRAME_UNREADABLE;
        if (h->type == HCC_EHCI) return frame_mmio(h, op + 0x0C);
        runtime = frame_mmio(h, 0x18) & 0xFFFFFFE0UL;
        if (runtime < 0x20) return FRAME_UNREADABLE;
        return frame_mmio(h, runtime);
    }
    return FRAME_UNREADABLE;
}

static void frame_log(const struct RdcuHost *h, const struct frame_sample *f,
                      const char *result, u32 host_ms, u32 frame_us)
{
    rdcu_log("dos: frame clock: ");
    rdcu_log(counters[h->type].name);
    rdcu_log(" at ");
    rdcu_logx(h->bdf);
    rdcu_log(rdcu_have_tsc ? " TSC " : " PIT ");
    rdcu_log(result);
    if (frame_us != FRAME_UNREADABLE) {
        rdcu_log(", host ms ");
        rdcu_logu(host_ms);
        rdcu_log(", counter us ");
        rdcu_logu(frame_us);
    }
    rdcu_log(", compared ");
    rdcu_logu(f->compared);
    rdcu_log(", skipped ");
    rdcu_logu(f->skipped);
    rdcu_log("\n");
}

void rdcu_frame_reset(const struct RdcuHost *h)
{
    struct frame_sample *f = &frames[h - rdcu_hcc];
    f->valid = f->compared = f->skipped = f->inconclusive = f->mismatch = 0;
}

static void frame_poll_one(const struct RdcuHost *h, struct frame_sample *f)
{
    u32 now = 0, raw = FRAME_UNREADABLE, elapsed, host_us, frame_us, diff;
    if (h->state == HCC_STARTED && h->cancel == RDCU_CANCEL_NONE &&
        !h->failed && !rdcu_hcc_fenced) {
        now = rdcu_ms();
        raw = frame_raw(h);
        if (rdcu_ms() - now > 1) raw = FRAME_UNREADABLE;
    }
    if (raw == FRAME_UNREADABLE) {
        if (f->valid && ++f->skipped == 1)
            frame_log(h, f, "unavailable", 0, FRAME_UNREADABLE);
        f->valid = 0;
        return;
    }

    if (f->valid) {
        elapsed = now - f->ms;
        frame_us = ((raw - f->raw) & counters[h->type].mask) * counters[h->type].unit_us;
        host_us = elapsed > FRAME_MAX_US / 1000 ? FRAME_MAX_US + 1 : elapsed * 1000;
        diff = host_us > frame_us ? host_us - frame_us : frame_us - host_us;
        /* Idle root ports can pause MFINDEX (xHCI 1.2, 4.14.2 and 5.4.1). */
        if (host_us > FRAME_MAX_US || frame_us > FRAME_MAX_US ||
            (h->type == HCC_XHCI && host_us > frame_us && diff > FRAME_LIMIT_US)) {
            ++f->skipped;
            if (!f->inconclusive) {
                f->inconclusive = 1;
                frame_log(h, f, "inconclusive", elapsed, frame_us);
            }
        } else {
            if (host_us < FRAME_MIN_US && frame_us < FRAME_MIN_US) return;
            ++f->compared;
            if (diff > FRAME_LIMIT_US && !f->mismatch) {
                f->mismatch = 1;
                frame_log(h, f, "mismatch", elapsed, frame_us);
            } else if (f->compared == 1 || (f->compared & 31) == 0) {
                frame_log(h, f, f->compared == 1 ? "pass" : "summary", elapsed, frame_us);
            }
        }
    }
    f->ms = now;
    f->raw = raw;
    f->valid = 1;
}

void rdcu_frame_poll(void)
{
    u32 i;
    for (i = 0; i < rdcu_hcc_n; ++i)
        frame_poll_one(&rdcu_hcc[i], &frames[i]);
}

#endif
