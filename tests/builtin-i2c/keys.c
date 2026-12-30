/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The keys of an I2C keyboard in RDCULAP.BIN: rdculapy.c behind rdculapg.c's reader and the
   pinned platform's ring (design record 0061, sections 4 and 6). */
#include <stdio.h>
#include <stdlib.h>
#include "core.h"
#include "rdculapg.h"
#include "rdculapy.h"
#include "evring.h"
#include "rdchpeer.h"

#define CHECK(x) do { if (!(x)) { \
    fprintf(stderr, "keys:%d: failed: %s\n", __LINE__, #x); exit(1); } } while (0)

static struct {
    struct win_event_ring h;
    struct win_event_entry entry[WIN_RING_COUNT];
} block;
static struct rdch_plat_link link;
static struct wincb control;
struct wincb *cb = &control;
static struct ky_state state;
static struct ky_block shared;
static struct rdch_peer_block peer;
#define TAKEN (peer.settings[KY_SET_KEYS] & 1)
#define DELAY (peer.settings[KY_SET_KEYS] >> KY_SET_DELAY & 3)
#define RATE (peer.settings[KY_SET_KEYS] >> KY_SET_RATE)
static unsigned long now = 1000;
static u8 queue[256];
static unsigned queued, waiting, pointers, port = 0x1C;
static int ready = 1;

u32 plat_ms(void) { return now; }
u8 inb(u16 p) { return p == 0x64 ? (u8)port : 0; }
unsigned kq_waiting(void) { return waiting; }
static int all_in = 1;
int kq_all_in(void) { return all_in; }
void kq_key(u8 b) { CHECK(queued < sizeof(queue)); queue[queued++] = b; }
void rdchring_log(const char *m) { (void)m; }
int pointer_route(void) { return RDCH_POINTER_BIOS; }
int pointer_ready(void) { return ready; }
int pointer_mailbox_ready(void) { return ready; }
int pointer_absolute_ready(unsigned slot, unsigned b) { (void)slot; (void)b; return ready; }
int pointer_begin_poll(void) { return 1; }
int pointer_level_changes(unsigned slot, unsigned b) { (void)slot; (void)b; return 0; }
void pointer_absolute(unsigned x, unsigned y) { (void)x; (void)y; }
void pointer_release_ring(void) { }
void pointer_deliver(unsigned s, int x, int y, int z, unsigned b, int a)
{ (void)s; (void)x; (void)y; (void)z; (void)b; (void)a; ++pointers; }

static void begin(int asked, int nokbc)
{
    keys_up();
    memset(&state, 0, sizeof(state));
    memset(&shared, 0, sizeof(shared));
    memset(&peer, 0, sizeof(peer));
    control.flags = CBF_I2CKBD;
    queued = waiting = 0;
    ready = 1;
    keys_init(&state, &shared, asked, nokbc, &peer);
    keys_poll();
}

static void key(unsigned code, unsigned flags) { ring_put_key(WIN_RING_SRC_MOD_I2C, (u16)code, (u8)flags); }
static void poll(void) { keys_poll(); rdchring_poll(&link); }
static int sent(const char *bytes, unsigned n)
{
    int same = queued == n && !memcmp(queue, bytes, n);

    queued = 0;
    return same;
}
#define SENT(s) sent(s, sizeof(s) - 1)

static void tap(unsigned code) { key(code, 0); poll(); now += 60; key(code, WIN_RING_KEY_BREAK); poll(); now += 60; }
static void other(unsigned byte) { shared.log[shared.head++ & (KY_LOG - 1)] = (u8)byte; }

int main(void)
{
    unsigned i;

    ring_init(&block.h, WIN_RING_COUNT);
    ++link.link_seq;
    link.state = RDCH_LINK_ATTACHED;
    link.ring_linear = (unsigned long)&block;
    rdchring_poll(&link);

    /* asked for or not, no controller, /NOKBC */
    begin(0, 0);
    CHECK(state.on == KY_OFF && !keys_wanted() && !TAKEN);
    tap(0x1E);
    CHECK(!queued);
    begin(1, 1);
    CHECK(state.on == KY_NOKBC && !keys_wanted());
    port = 0xFF;
    begin(1, 0);
    CHECK(state.on == KY_NOPORT && !keys_wanted());
    port = 0x1C;
    begin(1, 0);
    CHECK(state.on == KY_ON && keys_wanted() && TAKEN);
    CHECK(peer.settings_seq && !(peer.settings_seq & 1));

    /* the loader refuses it after all (no platform driver): the module lets the device be */
    state.on = KY_OFF; poll();
    CHECK(!keys_wanted() && !TAKEN && !(peer.settings_seq & 1));
    tap(0x1E);
    CHECK(!queued);
    begin(1, 0);

    /* whole keys, the grey ones, Pause */
    tap(0x1E);
    CHECK(SENT("\x1E\x9E"));
    key(0x48, WIN_RING_KEY_EXTENDED); poll();
    key(0x48, WIN_RING_KEY_EXTENDED | WIN_RING_KEY_BREAK); poll();
    CHECK(SENT("\xE0\x48\xE0\xC8"));
    key(KY_PAUSE, 0); poll();
    CHECK(SENT("\xE1\x1D\x45\xE1\x9D\xC5"));

    /* the BIOS's flags of what is down, for INT 19h */
    key(0x2A, 0); poll(); CHECK(shared.mods == 2);
    key(0x1D, WIN_RING_KEY_EXTENDED); key(0x38, 0); key(0x36, 0); poll(); CHECK(shared.mods == 15);
    waiting = 1; key(0x2A, WIN_RING_KEY_BREAK); poll(); poll(); CHECK(shared.mods == 15);
    waiting = 0; poll(); CHECK(shared.mods == 13);      /* its release has left the queue */
    keys_up(); poll(); CHECK(!shared.mods);
    queued = 0;

    /* a release without its press is not sent; a repeat is */
    key(0x20, WIN_RING_KEY_BREAK); poll();
    CHECK(!queued);
    key(0x20, 0); key(0x20, 0); poll();
    CHECK(SENT("\x20\x20"));

    /* no room: presses are dropped whole, a release never is */
    waiting = 12;
    key(0x21, 0); key(0x20, WIN_RING_KEY_BREAK); poll();
    CHECK(SENT("\xA0"));
    waiting = 11;
    key(0x48, WIN_RING_KEY_EXTENDED); poll();
    CHECK(!queued);
    waiting = 0;

    /* what the ring loses is followed by all keys up */
    key(0x2A, 0); key(0x1D, WIN_RING_KEY_EXTENDED); poll();
    queued = 0;
    for (i = 0; i < WIN_RING_COUNT + 2; i++) ring_put_pointer(WIN_RING_SRC_MOD_I2C, 0, 0, 0, 0, 0, i & 1);
    CHECK(block.h.flags & WIN_RING_OVERFLOW);
    poll(); ring_tick(); poll();
    CHECK(SENT("\xAA\xE0\x9D"));

    /* keys pass pointer entries that wait, once each */
    ready = 0;
    pointers = 0;
    ring_put_pointer(WIN_RING_SRC_MOD_I2C, 0, 1, 1, 0, 0, 0);
    key(0x1E, 0); poll(); poll();
    CHECK(SENT("\x1E") && !pointers);
    ready = 1;
    poll();
    CHECK(!queued && pointers == 1);
    key(0x1E, WIN_RING_KEY_BREAK); poll();
    CHECK(SENT("\x9E"));
    /* nor does a pointer nobody reads keep the keys out for ever */
    ready = 0;
    for (i = 0; i < 4 * WIN_RING_COUNT; i++) {
        ring_put_pointer(WIN_RING_SRC_MOD_I2C, 0, 1, 1, 0, 0, i & 1);
        if (!(i & 7)) poll();
    }
    poll();
    tap(0x1E);
    CHECK(SENT("\x1E\x9E"));
    ready = 1;
    poll();
    /* after the pad's stand-down: the keys alone */
    key(0x1E, 0); rdchring_keys(&link);
    key(0x1E, WIN_RING_KEY_BREAK); rdchring_keys(&link);
    CHECK(SENT("\x1E\x9E") && block.h.head == block.h.tail);

    /* the ring begun again: held keys go up */
    key(0x2A, 0); poll();
    queued = 0;
    ring_resume(); poll();
    CHECK(SENT("\xAA"));

    /* Windows' enhanced mode: held keys go up, and the loader hears whether all fitted */
    key(0x2A, 0); poll();
    queued = 0;
    all_in = 0; keys_leave();
    CHECK(SENT("\xAA") && shared.more == 1);
    all_in = 1; keys_leave();
    CHECK(!queued && !shared.more);

    /* the repeat's setting, and the end of a suspend, reach the module */
    CHECK(DELAY == 1 && !RATE);
    shared.typematics = 1; shared.rate = 0x1F; shared.delay = 3; poll();
    CHECK(DELAY == 3 && RATE == 31);
    for (i = 2; i < 260; i++) { shared.typematics = (u8)i; poll(); }
    i = peer.settings_seq;
    poll(); shared.typematics = 0; poll(); poll();
    CHECK(peer.settings_seq == i + 2 && DELAY == 3);
    state.resumes = 1; poll();
    CHECK(!peer.settings[8]);           /* the touch screens' */
    CHECK(peer.settings[KY_SET_RESUMES] == 1 && !(peer.settings_seq & 1));

    /* two keys that come from the firmware as well: let go, held keys up, said once */
    begin(1, 0);
    key(0x2A, 0); poll(); now += 300; poll();
    for (i = 0; i < 2; i++) {
        key(0x1E + i, 0); poll();
        now += 40; other(0x1E + i); poll();
        now += 40; other(0x9E + i); key(0x1E + i, WIN_RING_KEY_BREAK); poll();
        now += 300; poll();
    }
    CHECK(!keys_wanted() && shared.note && !TAKEN && !(control.flags & CBF_I2CKBD));
    for (i = 0; i < queued && queue[i] != 0xAA; i++) ;
    CHECK(i < queued);
    queued = 0;
    poll();
    CHECK(state.on == KY_OFF);          /* Setup's test of the driver in memory */
    tap(0x20);
    CHECK(!queued);
    /* the firmware's comes first */
    begin(1, 0);
    for (i = 0; i < 2; i++) {
        other(0x1E + i); poll();
        now += 40; key(0x1E + i, 0); poll();
        now += 40; other(0x9E + i); key(0x1E + i, WIN_RING_KEY_BREAK); poll();
        now += 300; poll();
    }
    CHECK(!keys_wanted());
    /* another keyboard's typing beside it is none of that: other keys, or far apart */
    begin(1, 0);
    for (i = 0; i < 20; i++) {
        key(0x10 + i % 8, 0); poll();
        now += 40; other(0x24 + i % 8); poll(); other(0xA4 + i % 8);
        key(0x10 + i % 8, WIN_RING_KEY_BREAK); poll(); now += 300; poll();
        tap(0x1E); now += 300; poll();
        other(0x1E); poll(); other(0x9E); now += 300; poll();
    }
    CHECK(keys_wanted());
    /* one press by chance, then one of its own that stays alone: counted anew */
    begin(1, 0);
    for (i = 0; i < 4; i++) {
        key(0x1E, 0); poll(); other(0x1E); poll(); other(0x9E);
        key(0x1E, WIN_RING_KEY_BREAK); poll(); now += 300; poll();
        tap(0x30); now += 300; poll();
    }
    CHECK(keys_wanted());
    /* the other keyboard's repeat is one press, its Pause none */
    begin(1, 0);
    other(0x1E); poll();
    for (i = 0; i < 10; i++) { other(0x1E); poll(); tap(0x1E); now += 300; poll(); }
    other(0xE1); other(0x1D); other(0x45); other(0xE1); other(0x9D); other(0xC5);
    tap(0x1D); tap(0x45); poll();
    CHECK(keys_wanted());
    puts("keys: passed");
    return 0;
}
