/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The peer block, settings, calibration and evidence of RDCULAPI.MOD's glue
   (src/builtin/dos/mod/rdculapi.c). From rdc-winhid's src/dos/test/modw2.c; the
   owner of the slot is RDCULAP.SYS here. */
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include "rdchi2c.h"
#include "rdculapis.h"

/* "RDLP" in memory: RDCULAP.SYS's INT 2Fh answer BX = 'RD', CX = 'LP' */
#define RDCULAP_OWNER 0x504C4452UL

static struct rdch_mod_caps caps = {
    RDCH_MOD_CLIENT_FREE_VERSION, RDCH_MOD_CAPS_SIZE, 0x8000000eUL
};
static struct rdch_mod_peer_slot slot = {
    RDCH_MOD_PEER_SLOT_SIGNATURE, RDCH_MOD_PEER_SLOT_VERSION,
    RDCH_MOD_PEER_SLOT_SIZE, RDCULAP_OWNER, 0, 0, 0
};
static struct rdch_peer_block peer = {
    { RDCH_PEER_SIGNATURE, RDCH_PEER_VERSION, RDCH_PEER_BLOCK_SIZE,
      1, 33, 49, 0, RDCH_PEER_SETTINGS_SIZE, RDCH_PEER_CALIB_SIZE }, 0, {0}, {{0}}, {0, 0, 0, {0}},
    {0, 0, 0, {{0}}, {0}}
};
const volatile struct rdch_mod_caps *rdch_mod_caps_import;
const volatile struct rdch_mod_peer_slot *rdch_mod_peer_import;
void (*rdch_mod_log_import)(const char *, ...);
void (*rdch_mod_pointer_import)(unsigned char, int, unsigned short, unsigned short,
    signed char, signed char, unsigned char);

static unsigned logs, ring_count, polls, starts, stops, setting;
uint32_t rdch_mod_test_ticks;
/* rdculapis.c's side: what it was given */
static struct { int set; unsigned char name; rdch_i32 q0; } fit[LAP_SCREENS];
static unsigned fits_done, screens_owed;
int lap_fit_set(unsigned i, const unsigned char *name, const unsigned char *bytes)
{
    struct rdch_cal_record r;
    fit[i].set = bytes && rdch_cal_decode(&r, bytes, RDCH_CAL_BYTES, 1) == RDCH_SEAL_VALID;
    if (fit[i].set) { fit[i].name = name[0]; fit[i].q0 = r.q[0]; }
    return fit[i].set || !bytes;
}
void lap_fits_done(void) { ++fits_done; }
void lap_screens_owed(void) { ++screens_owed; }
void lap_screens_poll(uint32_t tick) { (void)tick; }
void lap_screens_publish(void) {}

static unsigned tear, slot_tear, withdraw_slot, expect_retired, lock_tear;
static int absolute, rx, ry, wheel, pan, buttons;

volatile struct rdch_peer_block *rdch_mod_test_map(uint32_t address)
{
    assert(address == 0xd0000UL);
    return &peer;
}

void rdch_mod_test_slot_read(void)
{
    if (withdraw_slot) {
        slot.generation += 2;
        slot.owner = slot.linear = slot.length = 0;
        withdraw_slot = 0;
    }
}

void rdch_mod_test_copy(void)
{
    if (expect_retired) assert(!buttons && stops == 2);
    if (slot_tear) {
        slot.generation += 2;
        --slot_tear;
    }
    if (tear) {
        peer.settings_seq += 2;
        --tear;
    }
}

void rdch_mod_test_lock_copy(void)
{
    if (lock_tear) {
        peer.lock.seq += 2;
        peer.lock.flags = 0x40;
        peer.lock.source = 2;
        --lock_tear;
    }
}

static void log_line(const char *fmt, ...)
{
    assert(fmt != NULL);
    ++logs;
}

static void put(unsigned char source, int abs, unsigned short x, unsigned short y,
                signed char dz, signed char dw, unsigned char b)
{
    assert(source == WIN_RING_SRC_MOD_I2C);
    ++ring_count;
    absolute = abs;
    rx = abs ? x : (short)x;
    ry = abs ? y : (short)y;
    wheel = dz;
    pan = dw;
    buttons = b;
}

void rdch_mod_client_poll(const unsigned char *settings)
{
    unsigned char snapshot[] = {1, 2, 3};
    unsigned index;
    setting = settings[0];
    ++polls;
    index = rdch_mod_record(setting == 9 ? 9 : 2, 2, 3, 4, 5, 6, 7, 8);
    if (setting != 9) rdch_mod_snapshot(index, snapshot, sizeof(snapshot));
}
void rdch_mod_client_start(void) { ++starts; }
void rdch_mod_client_stop(void)
{
    ++stops;
    if (buttons) plat_mouse(0, 0, 0, 0, 0);
}

static void hold_button(void)
{
    plat_mouse(0, 0, 0, 0, 1);
    assert(buttons == 1);
}

static void publication_test(const char *mode)
{
    unsigned before = ring_count;
    hold_button();
    if (!strcmp(mode, "withdraw")) {
        slot.generation += 2;
        slot.linear = slot.length = 0;
        rdch_mod_poll();
        assert(stops == 2 && starts == 2 && !buttons);
        slot.linear = 0xd0000UL;
        slot.length = sizeof(peer);
    } else if (!strcmp(mode, "slot-read")) {
        unsigned before_poll = polls;
        withdraw_slot = 1;
        rdch_mod_poll();
        assert(!withdraw_slot && stops == 2 && starts == 2 && !buttons);
        assert(polls == before_poll);
        slot.owner = RDCULAP_OWNER;
        slot.linear = 0xd0000UL;
        slot.length = sizeof(peer);
    } else if (!strcmp(mode, "boundary")) {
        peer.settings_seq += 2;
        slot_tear = 1;
        rdch_mod_poll();
        assert(stops == 2 && starts == 2 && !buttons);
    } else {
        assert(!strcmp(mode, "replace"));
    }
    if (strcmp(mode, "boundary")) slot.generation += 2;
    peer.settings[0] = 13;
    peer.settings_seq += 2;
    expect_retired = 1;
    rdch_mod_poll();
    assert(starts == 3 && stops == 2 && setting == 13);
    assert(!buttons && ring_count == before + 2);
}

static void evidence_test(void)
{
    unsigned i;
    for (i = 0; i < 16; ++i) {
        rdch_mod_shutdown();
        rdch_mod_resume();
        rdch_mod_poll();
    }
    peer.settings[0] = 9;
    peer.settings_seq += 2;
    rdch_mod_poll();
    assert(peer.evidence.count == 16);
    assert(peer.evidence.records[0][0] == 2);
    assert(peer.evidence.records[15][0] == 9);
    assert(peer.evidence.snapshot[0] == 5);
    assert(peer.evidence.snapshot[4] == 0xff && peer.evidence.snapshot_size == 5);
}

/* the second place holds a fit or none; the position passes as it is, whatever the place */
static void sample(int there)
{
    unsigned before = ring_count;
    rdch_mod_mouse_abs(1, 24000, 32000, -3, 4, 2);
    assert(ring_count == before + 1 && absolute && rx == 24000 && ry == 32000);
    assert(wheel == -3 && pan == 4 && buttons == 2);
    assert(fit[1].set == there && (!there || (fit[1].name == 7 && fit[1].q0 == 4096)));
    assert(!fit[0].set && !fit[2].set && !fit[3].set);
}

static void expect_lock(unsigned seq, unsigned flags, unsigned source)
{
    const struct rdch_peer_lock *state = rdch_mod_lock_state();
    assert(state && state->seq == seq && state->flags == flags &&
           state->source == source && !state->reserved[3]);
}

static void calibration_test(void)
{
    struct rdch_cal_record record = {0};
    unsigned before;

    slot.generation = 2;
    slot.linear = 0xd0000UL;
    slot.length = sizeof(peer);
    peer.lock.seq = 1;
    rdch_mod_poll();
    assert(!rdch_mod_lock_state());
    sample(0);
    assert(screens_owed == 1);
    assert(peer.evidence.count == 1);

    record.mode = 2;
    record.points = 4;
    record.q[0] = 4096;
    record.q[4] = 8192;
    record.revision = 1;
    assert(rdch_cal_encode(peer.calib[1], RDCH_PEER_CALIB_SLOT_SIZE, &record));
    peer.settings[LAP_FIT_NAMES + LAP_NAME_SIZE] = 7;
    peer.settings_seq = 2;
    peer.lock.seq = 2;
    peer.lock.flags = 0x20;
    peer.lock.source = RDCH_DOS_LOCK_SOURCE_BIOS;
    rdch_mod_poll();
    sample(1);
    assert(fits_done == 2);
    expect_lock(2, 0x20, RDCH_DOS_LOCK_SOURCE_BIOS);

    memset(peer.calib[1], 0, sizeof(peer.calib[1]));
    peer.settings[0] = 7;
    peer.settings_seq = 3;
    peer.lock.seq = 3;
    peer.lock.flags = 0x10;
    rdch_mod_poll();
    assert(setting == 0);
    sample(1);
    expect_lock(2, 0x20, RDCH_DOS_LOCK_SOURCE_BIOS);

    peer.settings_seq = 4;
    peer.lock.seq = 4;
    tear = lock_tear = 1;
    rdch_mod_poll();
    assert(setting == 0);
    sample(1);
    expect_lock(2, 0x20, RDCH_DOS_LOCK_SOURCE_BIOS);
    rdch_mod_poll();
    assert(setting == 7);
    sample(0);
    expect_lock(6, 0x40, 2);

    peer.lock.seq = 8;
    peer.lock.flags = 0x10;
    rdch_mod_poll();
    expect_lock(8, 0x10, 2);

    before = peer.evidence.count;
    peer.calib[1][63] = 1;
    peer.settings_seq += 2;
    rdch_mod_poll();
    sample(0);
    assert(peer.evidence.count == before + 2);
    assert(peer.evidence.records[before][0] == 3);
    assert(peer.evidence.records[before][4] == 1);
    rdch_mod_poll();
    assert(peer.evidence.count == before + 3);
    assert(starts == 1 && !stops);
}

int main(int argc, char **argv)
{
    {
        static const unsigned char want[4] = { 'R', 'D', 'L', 'P' };
        uint32_t owner = RDCULAP_OWNER;

        assert(memcmp(&owner, want, sizeof(want)) == 0);
    }
    rdch_mod_caps_import = &caps;
    rdch_mod_peer_import = &slot;
    rdch_mod_log_import = log_line;
    rdch_mod_pointer_import = put;

    caps.version = 0x0122;
    caps.word = 0x8000000fUL;
    assert(rdch_mod_init() != 0);
    caps.version = RDCH_MOD_CLIENT_FREE_VERSION;
    assert(rdch_mod_init() != 0);
    caps.word = 0x8000001eUL;
    assert(rdch_mod_init() != 0);
    caps.word = 0x0000000eUL;
    assert(rdch_mod_init() != 0);
    caps.word = 0x8000000cUL;
    assert(rdch_mod_init() != 0);
    caps.word = 0x8000000eUL;
    rdch_mod_caps_import = NULL;
    rdch_mod_peer_import = NULL;
    assert(rdch_mod_init() != 0);
    rdch_mod_caps_import = &caps;
    rdch_mod_peer_import = &slot;
    assert(rdch_mod_init() == 0);
    if (argc > 1 && !strcmp(argv[1], "calibration")) {
        calibration_test();
        return 0;
    }
    logs = 0;
    rdch_mod_poll();
    rdch_mod_poll();
    /* RDCULAP.SYS not loaded yet: waited for in silence */
    assert(logs == 0 && polls == 0 && ring_count == 0);

    slot.linear = 0xd0000UL;
    slot.length = sizeof(peer);
    slot.generation = 1;
    rdch_mod_poll();
    assert(polls == 0);
    slot.generation = 2;
    slot.owner = 0;
    rdch_mod_poll();
    assert(polls == 0);
    slot.owner = RDCH_MOD_PEER_OWNER;           /* rdc-winhid's driver */
    rdch_mod_poll();
    assert(polls == 0);
    slot.owner = RDCULAP_OWNER;
    slot.length = RDCH_PEER_BLOCK_SIZE - 1;
    rdch_mod_poll();
    assert(polls == 0);
    slot.length = RDCH_PEER_MAX_SIZE + 1;
    rdch_mod_poll();
    assert(polls == 0);
    slot.length = RDCH_PEER_BLOCK_SIZE;
    peer.header.sig = 0;
    rdch_mod_poll();
    assert(polls == 0);
    peer.header.sig = RDCH_PEER_SIGNATURE;
    peer.settings_seq = 1;
    rdch_mod_poll();
    assert(polls == 0);
    peer.settings_seq = 2;
    tear = 1;
    rdch_mod_poll();
    assert(polls == 0);
    rdch_mod_poll();
    assert(starts == 1 && polls == 1 && setting == 0);
    assert(peer.evidence.seq == 2 && peer.evidence.count == 1);
    assert(peer.evidence.records[0][0] == 2);
    assert(peer.evidence.snapshot_size == 8 && peer.evidence.snapshot[7] == 3);

    peer.settings[0] = 7;
    peer.settings_seq++;
    rdch_mod_poll();
    assert(setting == 0);
    peer.settings_seq++;
    rdch_mod_poll();
    assert(setting == 7);
    plat_mouse(-40000, 40000, 128, -128, 5);
    assert(ring_count == 1 && !absolute && rx == -32767 && ry == 32767);
    assert(wheel == 127 && pan == -127 && buttons == 5);
    plat_mouse_abs(65000, 123, -3, 4, 2);
    assert(ring_count == 2 && absolute && rx == 65000 && ry == 123);
    assert(wheel == -3 && pan == 4 && buttons == 2);

    rdch_mod_shutdown();
    rdch_mod_poll();
    assert(polls == 3);
    rdch_mod_resume();
    rdch_mod_poll();
    assert(starts == 2 && stops == 1 && polls == 4);
    if (argc > 1) {
        if (!strcmp(argv[1], "evidence")) evidence_test();
        else publication_test(argv[1]);
        return 0;
    }
    slot.generation += 2;
    slot.linear = slot.length = 0;
    rdch_mod_poll();
    assert(stops == 2 && polls == 4);
    return 0;
}
