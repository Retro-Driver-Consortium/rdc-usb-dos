/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The I2C touch screens of RDCULAPI.MOD (design record 0062): which engines run, what each
   screen is called, its fit, and its raw positions while RDCULAPC.EXE reads them. rdc-winhid's
   i2c.c tells none of it; it calls TouchHostInit, hid_snap_i2c_new and kfree, which are this
   module's, and those three calls are enough. Everything here runs inside the module's poll. */
#define LAP_NAMES
#include "rdchi2c.h"
#include "rdculapis.h"

struct screen {
    void *state;                /* the engine's; NULL: the place is free */
    unsigned char name[LAP_NAME_SIZE];
    unsigned char fitted;       /* a fit is in force */
    unsigned char down[2], hold[2];     /* finger, pen: on the glass; given to nobody until it lifts */
    unsigned char bad;          /* the transfers fail since bad_tick */
    uint32_t bus, bad_tick;
    rdch_i32 q[6];              /* that fit */
};

#define LAP_DEAD_TICKS 18

static struct screen screens[LAP_SCREENS];
static struct {
    unsigned char name[LAP_NAME_SIZE], set;
    struct rdch_cal_record record;
} fits[LAP_SCREENS];
static unsigned char asked, beat, sample_count, names_owed;
static uint32_t beat_tick, tick_now, last_bus;

/* What the pointer had of the screen is let go, and a finger still on it is not a new touch. */
static void let_go(struct screen *s)
{
    TouchHostRelease(s->state);
    s->hold[0] = s->down[0];
    s->hold[1] = s->down[1];
}

static void fit(struct screen *s)
{
    unsigned i, k;

    if (!s->state || !s->name[0]) return;
    for (i = 0; i < LAP_SCREENS; ++i)
        if (fits[i].set && lap_same_name(fits[i].name, s->name)) break;
    if (i == LAP_SCREENS) {
        if (!s->fitted) return;
    } else if (s->fitted) {             /* the same as before: a drag there goes on */
        for (k = 0; k < 6 && fits[i].record.q[k] == s->q[k]; ++k) {}
        if (k == 6) return;
    }
    let_go(s);
    s->fitted = 0;
    TouchHostSetFit(s->state, 0);
    if (i == LAP_SCREENS || !TouchHostSetFit(s->state, &fits[i].record)) return;
    for (k = 0; k < 6; ++k) s->q[k] = fits[i].record.q[k];
    s->fitted = 1;
}

/* A fit is taken where its record is one of a screen and its check is right. record: 64 bytes, or
   NULL for none. Zero where it is refused. */
int lap_fit_set(unsigned i, const unsigned char *name, const unsigned char *bytes)
{
    struct rdch_cal_record record;
    unsigned k;

    fits[i].set = 0;
    if (!bytes) return 1;
    if (!name[0] || lap_fit_check(name, bytes) !=
            (name[LAP_NAME_CHECK] | (unsigned)name[LAP_NAME_CHECK + 1] << 8) ||
        rdch_cal_decode(&record, bytes, RDCH_CAL_BYTES, 1) != RDCH_SEAL_VALID ||
        record.mode != 2 || !rdch_cal_matches_port(&record, 0, 0)) return 0;
    for (k = 0; k < LAP_NAME_SIZE; ++k) fits[i].name[k] = name[k];
    fits[i].record = record;
    fits[i].set = 1;
    return 1;
}

void lap_fits_done(void)
{
    unsigned i;
    for (i = 0; i < LAP_SCREENS; ++i) fit(&screens[i]);
}

static int reads(const struct screen *s)
{
    return asked && (asked == LAP_ASK_ANY || asked == (unsigned)(s - screens) + 1);
}

/* Every contact of a screen, before the fit and the gestures. Nonzero keeps it from them. */
static int gate(void *ctx, const struct tw_frame *f)
{
    struct screen *s = ctx;
    unsigned touching = f->physical_flags, i, tool = f->app == TW_APP_PEN;
    volatile unsigned char *p;
    uint32_t flags;

    for (i = 0; i < f->n; ++i) touching |= f->c[i].flags;
    s->down[tool] = (unsigned char)((touching & (TW_CF_TIP | TW_CF_RANGE)) != 0);
    if (s->hold[tool]) {
        s->hold[tool] = s->down[tool];
        return 1;
    }
    if (!reads(s)) {
        /* Three fingers and more mean nothing here, and are not two that lift. */
        if (tool || (f->n <= 2 && f->physical_contacts <= 2)) return 0;
        let_go(s);
        return 1;
    }
    p = rdch_mod_settings(&flags);
    if (p) {
        p += LAP_SAMPLE;
        if (f->n) {
            p[LAP_S_X] = (unsigned char)f->c[0].x;
            p[LAP_S_X + 1] = (unsigned char)(f->c[0].x >> 8);
            p[LAP_S_Y] = (unsigned char)f->c[0].y;
            p[LAP_S_Y + 1] = (unsigned char)(f->c[0].y >> 8);
        }
        p[LAP_S_FLAGS] = (unsigned char)((f->n && f->c[0].flags & TW_CF_TIP ? LAP_S_DOWN : 0) |
            (f->n > 1 || f->physical_contacts > 1 ? LAP_S_MORE : 0) |
            ((unsigned)(s - screens) + 1) << LAP_S_SCREEN);
        p[LAP_S_COUNT] = ++sample_count;
        rdch_mod_settings_end(flags);
    }
    return 1;
}

/* The build gives touchhost.c's own function this name. */
int lap_engine_init(void *state, const unsigned char *rd, int rdlen, const struct tw_config *cfg,
                    TOUCHHOST_SINK sink, void *ctx, unsigned char *mode, int max, unsigned char *id);

int TouchHostInit(void *state, const unsigned char *rd, int rdlen, const struct tw_config *cfg,
                  TOUCHHOST_SINK sink, void *ctx, unsigned char *mode, int max, unsigned char *id)
{
    int n = lap_engine_init(state, rd, rdlen, cfg, sink, ctx, mode, max, id);
    static const struct screen empty;
    unsigned i;

    if (n <= 0) return n;
    for (i = 0; i < LAP_SCREENS && screens[i].state; ++i) {}
    if (i == LAP_SCREENS) return n;     /* it works, and cannot be calibrated */
    screens[i] = empty;
    screens[i].state = state;
    TouchHostSetGate(state, gate, &screens[i]);
    return n;
}

/* The device just set up. hid is its HID descriptor (HID over I2C 1.0, section 5.1.1: vendor
   at 20, product at 22). Without a path, for a device found by a probe, its controller's PCI
   place stands for it. */
void lap_screen_named(const char *path, uint32_t owner, unsigned address, const unsigned char *hid)
{
    unsigned i, n;
    unsigned char *name;
    uint32_t crc;

    for (i = 0; i < LAP_SCREENS; ++i)
        if (screens[i].state && !screens[i].name[0]) break;
    if (i == LAP_SCREENS || !hid) return;
    for (n = 0; path && path[n]; ++n) {}
    crc = n ? rdch_crc32(0, path, n) : rdch_crc32(0, &owner, sizeof(owner));
    name = screens[i].name;
    name[0] = LAP_KIND_I2C;
    name[1] = (unsigned char)address;
    for (n = 0; n < 4; ++n) {
        name[2 + n] = hid[20 + n];
        name[8 + n] = (unsigned char)(crc >> (n * 8));
    }
    name[6] = name[7] = 0;
    screens[i].bus = last_bus;          /* the set-up's transfers were this device's */
    names_owed = 1;
    fit(&screens[i]);
}

void lap_screen_gone(const void *state)
{
    unsigned i;

    for (i = 0; i < LAP_SCREENS; ++i)
        if (state && screens[i].state == state) {
            screens[i].state = 0;
            names_owed = 1;
        }
}

/* A report whose length the device code passes over; 0 and FFFFh say that there is none. */
int lap_length_bad(const unsigned char *report, unsigned room)
{
    unsigned length = report[0] | (unsigned)report[1] << 8;
    return length == 1 || length == 2 || (length > room && length != 0xFFFF);
}

/* Every transfer. A screen that fails for a second with a finger on it holds nothing any more:
   no report will say that the finger has lifted. */
void lap_screen_moved(uint32_t bus, unsigned address, int failed)
{
    unsigned i;

    last_bus = bus;
    for (i = 0; i < LAP_SCREENS; ++i) {
        struct screen *s = &screens[i];
        if (!s->state || !s->name[0] || s->bus != bus || s->name[1] != address) continue;
        if (failed && !s->bad) s->bad_tick = tick_now;
        s->bad = (unsigned char)(failed != 0);
    }
}

/* A new peer block holds no names yet. */
void lap_screens_owed(void)
{
    names_owed = 1;
}

/* Once a poll: what the program asks for, for as long as its beat goes on. */
void lap_screens_poll(uint32_t tick)
{
    volatile unsigned char *p;
    unsigned char now = 0, was = asked;
    uint32_t flags;
    unsigned i;

    tick_now = tick;
    for (i = 0; i < LAP_SCREENS; ++i) {
        struct screen *s = &screens[i];
        if (!s->state || !s->bad || (tick >= s->bad_tick && tick - s->bad_tick < LAP_DEAD_TICKS)) continue;
        s->bad = 0;
        if (s->down[0] || s->down[1]) let_go(s);
    }
    p = rdch_mod_settings(&flags);
    if (p) {
        now = p[LAP_ASK];
        if (p[LAP_BEAT] != beat || tick < beat_tick) {  /* or midnight */
            beat = p[LAP_BEAT];
            beat_tick = tick;
        }
        rdch_mod_settings_end(flags);
    }
    if (tick - beat_tick >= LAP_LEASE_TICKS) now = 0;
    if (now == was) return;
    for (i = 0; i < LAP_SCREENS; ++i) {
        struct screen *s = &screens[i];
        int before = reads(s);
        asked = now;
        if (s->state && before != reads(s)) let_go(s);
        asked = was;
    }
    asked = now;
}

void lap_screens_publish(void)
{
    volatile unsigned char *p;
    uint32_t flags;
    unsigned i, k, seq;

    if (!names_owed) return;
    p = rdch_mod_settings(&flags);
    if (!p) return;
    seq = (p[LAP_SEEN_SEQ] | (unsigned)p[LAP_SEEN_SEQ + 1] << 8) | 1U;
    p[LAP_SEEN_SEQ] = (unsigned char)seq;
    for (i = 0; i < LAP_SCREENS; ++i)
        for (k = 0; k < LAP_NAME_SIZE; ++k)
            p[LAP_SEEN + i * LAP_NAME_SIZE + k] = screens[i].state ? screens[i].name[k] : 0;
    ++seq;
    p[LAP_SEEN_SEQ + 1] = (unsigned char)(seq >> 8);
    p[LAP_SEEN_SEQ] = (unsigned char)seq;
    names_owed = 0;
    rdch_mod_settings_end(flags);
}
