/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The I2C touch screens of RDCULAPI.MOD (design record 0062): the real engine of the pin, the
   real peer block code and rdculapis.c, driven as i2c.c drives them. */
#define LAP_NAMES
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include "rdchi2c.h"
#include "rdculapis.h"

static struct rdch_mod_caps caps = { RDCH_MOD_CLIENT_FREE_VERSION, RDCH_MOD_CAPS_SIZE, 0x8000000eUL };
static struct rdch_mod_peer_slot slot = {
    RDCH_MOD_PEER_SLOT_SIGNATURE, RDCH_MOD_PEER_SLOT_VERSION, RDCH_MOD_PEER_SLOT_SIZE,
    0x504C4452UL, 0xd0000UL, RDCH_PEER_BLOCK_SIZE, 2
};
static struct rdch_peer_block peer = {
    { RDCH_PEER_SIGNATURE, RDCH_PEER_VERSION, RDCH_PEER_BLOCK_SIZE, 1, 33, 49, 0,
      RDCH_PEER_SETTINGS_SIZE, RDCH_PEER_CALIB_SIZE }, 0, {0}, {{0}}, {0, 0, 0, {0}},
    {0, 0, 0, {{0}}, {0}}
};
const volatile struct rdch_mod_caps *rdch_mod_caps_import = &caps;
const volatile struct rdch_mod_peer_slot *rdch_mod_peer_import = &slot;
void (*rdch_mod_log_import)(const char *, ...);
void (*rdch_mod_pointer_import)(unsigned char, int, unsigned short, unsigned short, signed char,
    signed char, unsigned char);
uint32_t rdch_mod_test_ticks = 1000;
volatile struct rdch_peer_block *rdch_mod_test_map(uint32_t a) { (void)a; return &peer; }
void rdch_mod_test_slot_read(void) {}
void rdch_mod_test_copy(void) {}
void rdch_mod_test_lock_copy(void) {}
void rdch_mod_client_start(void) {}
void rdch_mod_client_stop(void) {}
void rdch_mod_client_poll(const unsigned char *s) { (void)s; }

/* a finger's collection: tip, an 8-bit contact id, X and Y of 0 to 4095 */
#define FINGER 0x09,0x22, 0xA1,0x02, 0x09,0x42, 0x15,0x00, 0x25,0x01, 0x75,0x01, 0x95,0x01, \
    0x81,0x02, 0x95,0x07, 0x81,0x03, 0x75,0x08, 0x09,0x51, 0x95,0x01, 0x25,0x7F, 0x81,0x02, \
    0x05,0x01, 0x26,0xFF,0x0F, 0x75,0x10, 0x09,0x30, 0x81,0x02, 0x09,0x31, 0x81,0x02, \
    0x05,0x0D, 0xC0
static const unsigned char descriptor[] = {
    0x05,0x0D, 0x09,0x04, 0xA1,0x01, 0x85,0x01, FINGER, FINGER,
    0x09,0x54, 0x15,0x00, 0x25,0x02, 0x75,0x08, 0x95,0x01, 0x81,0x02, 0xC0 };

static struct { unsigned n, x, y, buttons, seen, ups; int wheel, keys; } got;
static void sink(void *ctx, const struct touchhost_event *e)
{
    (void)ctx;
    if (e->kind != TOUCHHOST_POINTER) { ++got.keys; return; }
    ++got.n;
    got.x = e->data.pointer.x;
    got.y = e->data.pointer.y;
    if (got.buttons && !e->data.pointer.buttons) ++got.ups;
    got.buttons = e->data.pointer.buttons;
    got.seen |= got.buttons;
    got.wheel += e->data.pointer.wheel;
}

static tw_u32 now = 5000;
static unsigned char hid[30];
static void *screen(const char *path, unsigned address)
{
    void *state = calloc(1, TouchHostSize());
    struct tw_config cfg;
    unsigned char mode[8], id;
    tw_config_default(&cfg);
    tw_config_set(&cfg, "PinchZoom", 0);
    tw_config_set(&cfg, "MultiFinger", 0);
    assert(TouchHostInit(state, descriptor, sizeof(descriptor), &cfg, sink, 0, mode, 8, &id) > 0);
    lap_screen_named(path, 0x1500, address, hid);
    return state;
}

static void touch(void *state, unsigned n, unsigned x, unsigned y, unsigned x2, unsigned y2)
{
    unsigned char r[14] = {1};
    r[1] = n > 0; r[3] = (unsigned char)x; r[4] = (unsigned char)(x >> 8);
    r[5] = (unsigned char)y; r[6] = (unsigned char)(y >> 8);
    r[7] = n > 1; r[8] = 1; r[9] = (unsigned char)x2; r[10] = (unsigned char)(x2 >> 8);
    r[11] = (unsigned char)y2; r[12] = (unsigned char)(y2 >> 8); r[13] = (unsigned char)(n ? n : 1);
    TouchHostReport(state, r, sizeof(r), now);
}
static void three(void *state)          /* the third in a second report, as a hybrid screen has it */
{
    unsigned char r[14] = { 1, 1, 0, 0xDC, 5, 0xD0, 7, 1, 1, 0xC4, 9, 0xD0, 7, 3 };
    TouchHostReport(state, r, sizeof(r), now);
    r[2] = 2; r[7] = 0; r[13] = 0;
    TouchHostReport(state, r, sizeof(r), now);
}
static void wait(void *state, unsigned ms)
{
    while (ms) { now += 10; ms -= 10; TouchHostTick(state, now); }
}
static void fresh(void) { memset(&got, 0, sizeof(got)); }
static void one(void *s, unsigned x, unsigned y) { touch(s, 1, x, y, 0, 0); }
static void up(void *s) { touch(s, 0, 0, 0, 0, 0); }
static void tap(void *s, unsigned x, unsigned y)
{
    one(s, x, y); wait(s, 100); up(s); wait(s, 700);
}
static volatile unsigned char *sample(void) { return peer.settings + LAP_SAMPLE; }
static unsigned beat;
static void ask(unsigned what)
{
    peer.settings[LAP_BEAT] = (unsigned char)++beat;
    peer.settings[LAP_ASK] = (unsigned char)what;
    rdch_mod_poll();
}
static int near(unsigned a, unsigned b) { return a - b + 40 <= 80; }

static void gestures(void)
{
    void *s = screen("\\_SB.PCI0.I2C1", 0x10);
    fresh();
    one(s, 2048, 1024);
    wait(s, 100);
    assert(!got.buttons && near(got.x, 32776) && near(got.y, 16388));
    up(s);
    wait(s, 700);
    assert(got.seen == 1 && got.ups == 1 && !got.buttons);
    fresh();                                    /* held still: the right button */
    one(s, 2048, 1024);
    wait(s, 800);
    up(s);
    wait(s, 700);
    assert(got.seen == 1);
    fresh();
    one(s, 2048, 1024);
    wait(s, 1000);
    up(s);
    wait(s, 100);
    assert(got.seen == 2 && got.ups == 1);
    fresh();                                    /* moved: the left button is held */
    one(s, 1000, 1000);
    now += 20;
    one(s, 1500, 1000);
    now += 20;
    one(s, 2000, 1000);
    assert(got.buttons == 1 && near(got.x, 32008));
    up(s);
    wait(s, 100);
    assert(!got.buttons && got.ups == 1);
    fresh();                                    /* three fingers: nothing, and no right click */
    touch(s, 2, 1500, 2000, 2500, 2000);
    now += 20;
    three(s);
    up(s);
    wait(s, 700);
    assert(!got.seen && !got.wheel);
    tap(s, 2048, 1024);
    assert(got.seen == 1);
    fresh();                                    /* two fingers apart: no key; together: wheel */
    touch(s, 2, 1500, 2000, 2500, 2000);
    for (unsigned i = 1; i < 10; ++i) { now += 20; touch(s, 2, 1500 - 100 * i, 2000, 2500 + 100 * i, 2000); }
    up(s);
    wait(s, 700);
    assert(!got.keys && !got.buttons);
    fresh();
    touch(s, 2, 1500, 1000, 1700, 1000);
    for (unsigned i = 1; i < 10; ++i) { now += 20; touch(s, 2, 1500, 1000 + 200 * i, 1700, 1000 + 200 * i); }
    up(s);
    wait(s, 700);
    assert(got.wheel && !got.keys && !got.seen);
}

static void names(void)
{
    volatile unsigned char *p = peer.settings;
    void *a, *b;
    unsigned char first[LAP_NAME_SIZE];
    uint32_t crc = rdch_crc32(0, "\\_SB.PCI0.I2C1", 14);

    hid[20] = 0xF3; hid[21] = 4; hid[22] = 0x1C; hid[23] = 0x2A;
    a = screen("\\_SB.PCI0.I2C1", 0x10);
    lap_screen_named("other", 1, 0x20, hid);    /* no engine waits for a name */
    rdch_mod_poll();
    assert(!(p[LAP_SEEN_SEQ] & 1) && p[LAP_SEEN_SEQ] == 4);
    assert(p[LAP_SEEN] == LAP_KIND_I2C && p[LAP_SEEN + 1] == 0x10 && p[LAP_SEEN + 2] == 0xF3 &&
           p[LAP_SEEN + 4] == 0x1C && p[LAP_SEEN + 8] == (crc & 0xFF) && p[LAP_SEEN + 11] == crc >> 24);
    memcpy(first, (void *)(p + LAP_SEEN), sizeof(first));
    b = screen("\\_SB.PCI0.I2C2", 0x10);
    rdch_mod_poll();
    assert(memcmp(first, (void *)(p + LAP_SEEN), 12) == 0);
    assert(p[LAP_SEEN + 12] == 1 && memcmp(first, (void *)(p + LAP_SEEN + 12), 12));
    lap_screen_gone(a);
    rdch_mod_poll();
    assert(!p[LAP_SEEN] && p[LAP_SEEN + 12] == 1);
    b = screen(0, 0x10);                        /* found by a probe: the controller's place */
    rdch_mod_poll();
    assert(p[LAP_SEEN] == 1 && memcmp((void *)(p + LAP_SEEN + 8), (void *)(p + LAP_SEEN + 20), 4));
    /* a new block gets the names afresh */
    memset(peer.settings + LAP_SEEN, 0, 48);
    slot.generation += 2;
    rdch_mod_poll();
    assert(p[LAP_SEEN] == 1 && p[LAP_SEEN + 12] == 1);
    (void)b;
}

static void put_fit(unsigned at, const unsigned char *name, long q0, long q2)
{
    struct rdch_cal_record r = {0};
    r.mode = 2; r.points = 4; r.q[0] = q0; r.q[2] = q2; r.q[4] = 16384; r.revision = 1;
    if (name) assert(rdch_cal_encode(peer.calib[at], 64, &r));
    else memset(peer.calib[at], 0, 64);
    memset(peer.settings + LAP_FIT_NAMES + at * 12, 0, 12);
    if (name) {
        unsigned check = lap_fit_check(name, peer.calib[at]);
        memcpy(peer.settings + LAP_FIT_NAMES + at * 12, name, 12);
        peer.settings[LAP_FIT_NAMES + at * 12 + 6] = (unsigned char)check;
        peer.settings[LAP_FIT_NAMES + at * 12 + 7] = (unsigned char)(check >> 8);
    }
    peer.settings_seq = (uint16_t)((peer.settings_seq | 1) + 1);
}

static void fits(void)
{
    unsigned char name[12], other[12];
    struct rdch_cal_point in = {32776, 16388}, want;
    static const rdch_i32 q[6] = { 8192, 0, 4096, 0, 16384, 0 };
    void *s = screen("\\_SB.PCI0.I2C1", 0x10), *late;

    rdch_mod_poll();
    memcpy(name, peer.settings + LAP_SEEN, 12);
    memcpy(other, name, 12);
    other[8] ^= 1;
    rdch_cal_apply_affine(q, in, &want);
    put_fit(1, other, 8192, 4096);              /* another screen's */
    rdch_mod_poll();
    fresh(); tap(s, 2048, 1024);
    assert(near(got.x, 32776));
    put_fit(2, name, 8192, 4096);
    rdch_mod_poll();
    fresh(); tap(s, 2048, 1024);
    assert(near(got.x, want.x) && !near(got.x, 32776) && got.seen == 1);
    late = screen("\\_SB.PCI0.I2C2", 0x10);     /* a fit that waits for its screen */
    rdch_mod_poll();
    memcpy(other, peer.settings + LAP_SEEN + 12, 12);
    lap_screen_gone(late);
    put_fit(0, other, 8192, 4096);
    rdch_mod_poll();
    late = screen("\\_SB.PCI0.I2C2", 0x10);
    fresh(); tap(late, 2048, 1024);
    assert(near(got.x, want.x));
    peer.calib[2][16] ^= 1;                     /* a broken record is no fit, though it still maps */
    peer.settings_seq = (uint16_t)(peer.settings_seq + 2);
    rdch_mod_poll();
    fresh(); tap(s, 2048, 1024);
    assert(near(got.x, 32776));
    put_fit(2, name, 8192, 4096);               /* put in force while a finger holds a drag */
    peer.settings_seq = (uint16_t)(peer.settings_seq - 2);
    fresh();
    one(s, 1000, 1000); now += 20; one(s, 2000, 1000);
    assert(got.buttons == 1);
    peer.settings_seq = (uint16_t)(peer.settings_seq + 2);
    rdch_mod_poll();
    assert(!got.buttons);
    fresh(); now += 20; one(s, 3000, 1000);
    assert(!got.n);
    up(s); wait(s, 700);
    tap(s, 2048, 1024);
    assert(near(got.x, want.x) && got.seen == 1);
    one(s, 1000, 1000); now += 20; one(s, 2000, 1000);
    put_fit(0, 0, 0, 0);                        /* another's changes: a drag here goes on */
    fresh();
    rdch_mod_poll();
    now += 20; one(s, 2100, 1000);
    assert(got.buttons == 1);
    up(s); wait(s, 700);
    put_fit(2, 0, 0, 0);                        /* taken away */
    rdch_mod_poll();
    fresh(); tap(s, 2048, 1024);
    assert(near(got.x, 32776));
}

static void capture(void)
{
    void *a = screen("\\_SB.PCI0.I2C1", 0x10), *b = screen("\\_SB.PCI0.I2C2", 0x10);
    unsigned char name[12];
    unsigned count;

    rdch_mod_poll();
    memcpy(name, peer.settings + LAP_SEEN, 12);
    put_fit(0, name, 8192, 4096);
    rdch_mod_poll();
    fresh();
    one(a, 1000, 1000); now += 20; one(a, 2000, 1000);
    assert(got.buttons == 1);
    count = sample()[LAP_S_COUNT];
    ask(1);                                     /* a held button is let go, the finger is no sample */
    assert(!got.buttons && got.ups == 1);
    fresh();
    now += 20; one(a, 2100, 1000);
    assert(!got.n && sample()[LAP_S_COUNT] == count);
    up(a);
    one(a, 2048, 1024);                         /* raw, with the fit in force */
    assert(!got.n && sample()[LAP_S_COUNT] != count);
    assert(near(sample()[LAP_S_X] | sample()[LAP_S_X + 1] << 8, 32776));
    assert(near(sample()[LAP_S_Y] | sample()[LAP_S_Y + 1] << 8, 16388));
    assert(sample()[LAP_S_FLAGS] == (LAP_S_DOWN | 1 << LAP_S_SCREEN));
    touch(a, 2, 2048, 1024, 3000, 3000);
    assert(sample()[LAP_S_FLAGS] == (LAP_S_DOWN | LAP_S_MORE | 1 << LAP_S_SCREEN));
    up(a);
    assert(sample()[LAP_S_FLAGS] == 1 << LAP_S_SCREEN && !got.n);
    tap(b, 2048, 1024);                         /* the other one goes on */
    assert(got.seen == 1);
    ask(LAP_ASK_ANY);
    fresh(); one(b, 100, 100);
    assert(!got.n && sample()[LAP_S_FLAGS] == (LAP_S_DOWN | 2 << LAP_S_SCREEN));
    /* the program is gone, its finger still there: three seconds, and a lift */
    rdch_mod_test_ticks += LAP_LEASE_TICKS - 1;
    rdch_mod_poll();
    one(b, 200, 100);
    assert(!got.n);
    count = sample()[LAP_S_COUNT];
    rdch_mod_test_ticks += 1;
    rdch_mod_poll();
    one(b, 300, 100);
    assert(!got.n && sample()[LAP_S_COUNT] == count);
    up(b); wait(b, 100);
    assert(!got.seen);
    tap(b, 2048, 1024);
    assert(got.seen == 1);
    rdch_mod_poll();
    fresh(); tap(a, 2048, 1024);
    assert(got.seen == 1);
    ask(1);                                     /* the clock goes back at midnight */
    rdch_mod_test_ticks = 3;
    rdch_mod_poll();
    fresh(); tap(a, 2048, 1024);
    assert(!got.n);
    rdch_mod_test_ticks += LAP_LEASE_TICKS;
    rdch_mod_poll();
    tap(a, 2048, 1024);
    assert(got.seen == 1);
    ask(1);                                     /* the screen goes while it is read */
    lap_screen_gone(a);
    free(a);
    ask(0);
    rdch_mod_poll();
    assert(!peer.settings[LAP_SEEN]);
}

/* A screen whose transfers fail with a finger on it: the button is let go after a second. */
static void dead(void)
{
    void *s;
    unsigned i;

    {
        static const unsigned char wrong[4][2] = { { 1, 0 }, { 2, 0 }, { 33, 0 }, { 0, 0x80 } };
        static const unsigned char right[4][2] = { { 0, 0 }, { 0xFF, 0xFF }, { 3, 0 }, { 32, 0 } };
        for (i = 0; i < 4; ++i) assert(lap_length_bad(wrong[i], 32) && !lap_length_bad(right[i], 32));
    }
    lap_screen_moved(3, 0x10, 0);
    s = screen("\\_SB.PCI0.I2C1", 0x10);
    rdch_mod_poll();
    fresh();
    one(s, 1000, 1000); now += 20; one(s, 2000, 1000);
    assert(got.buttons == 1);
    for (i = 0; i < 30; ++i) {                  /* another device fails, and this one now and then */
        lap_screen_moved(3, 0x11, 1);
        lap_screen_moved(4, 0x10, 1);
        lap_screen_moved(3, 0x10, i & 1);
        ++rdch_mod_test_ticks;
        rdch_mod_poll();
    }
    lap_screen_moved(3, 0x10, 0);
    assert(got.buttons == 1);
    for (i = 0; i < 17; ++i) { lap_screen_moved(3, 0x10, 1); rdch_mod_poll(); ++rdch_mod_test_ticks; }
    assert(got.buttons == 1);
    for (i = 0; i < 3; ++i) { lap_screen_moved(3, 0x10, 1); rdch_mod_poll(); ++rdch_mod_test_ticks; }
    assert(!got.buttons && got.ups == 1);
    lap_screen_moved(3, 0x10, 0);
    fresh(); one(s, 2100, 1000);                /* it is back, the finger still there */
    assert(!got.n);
    up(s); wait(s, 700);
    tap(s, 2048, 1024);
    assert(got.seen == 1);
}

/* A pen that leaves is no lift of the finger that a program's end has left on the glass. */
static void pens(void)
{
    void *s = screen("\\_SB.PCI0.I2C1", 0x10);
    struct tw_frame f = {0};

    rdch_mod_poll();
    ask(1);
    one(s, 1000, 1000);
    ask(0);
    f.app = TW_APP_PEN;
    TouchHostFrame(s, &f, now);
    fresh(); now += 20; one(s, 1000, 1000); now += 20; one(s, 2000, 1000);
    assert(!got.n);
    up(s); wait(s, 700);
    tap(s, 2048, 1024);
    assert(got.seen == 1);
}

int main(int argc, char **argv)
{
    const char *what = argc > 1 ? argv[1] : "";
    rdch_mod_poll();
    if (!strcmp(what, "gestures")) gestures();
    else if (!strcmp(what, "names")) names();
    else if (!strcmp(what, "fits")) fits();
    else if (!strcmp(what, "capture")) capture();
    else if (!strcmp(what, "dead")) dead();
    else if (!strcmp(what, "pens")) pens();
    else return 2;
    return 0;
}
