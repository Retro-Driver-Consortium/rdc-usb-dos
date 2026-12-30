/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "rdchi2c.h"
#include "rdculapis.h"
#ifndef RDCH_MOD_TEST
#include "core.h"
#endif

/* RDCULAP.BIN's own two bytes follow the platform's words (rdculapy.h, KY_SET_*) */
#define SETTINGS_KEPT 8
static unsigned char active_settings[SETTINGS_KEPT];
static unsigned char settings[RDCH_PEER_SETTINGS_SIZE - 2];
static unsigned char calibration[RDCH_PEER_CALIB_COUNT][RDCH_PEER_CALIB_SLOT_SIZE];
static struct rdch_peer_lock lock_state;
static struct rdch_peer_evidence evidence;
static unsigned evidence_dirty;
static uint32_t evidence_dropped;

/* who fills the platform's peer slot: RDCULAP.SYS, by its INT 2Fh letters "RD" "LP"
   (rdculap.asm), where rdc-winhid's driver has "RD" "CH" */
#define RDCULAP_PEER_OWNER 0x504C4452UL
#define SNAPSHOT_INDEX 4
#define SNAPSHOT_DATA 5
#define SNAPSHOT_NONE 0xff
static uint32_t generation, peer_linear;
typedef char calib_slot_layout[RDCH_CAL_BYTES == RDCH_PEER_CALIB_SLOT_SIZE &&
    LAP_SCREENS == RDCH_PEER_CALIB_COUNT && LAP_END <= RDCH_PEER_SETTINGS_SIZE - 2 ? 1 : -1];
static uint16_t settings_seq;
static int complete, started, suspended, restart;
static int in_poll;

static volatile struct rdch_peer_block *peer_at(uint32_t linear)
{
#ifdef RDCH_MOD_TEST
    return rdch_mod_test_map(linear);
#else
    return (volatile struct rdch_peer_block *)linear;
#endif
}

static int valid_header(const volatile struct rdch_peer_header *h)
{
    return h->sig == RDCH_PEER_SIGNATURE && h->version == RDCH_PEER_VERSION &&
           h->size == RDCH_PEER_BLOCK_SIZE && !h->reserved &&
           h->settings_off == RDCH_PEER_SETTINGS_OFF / RDCH_PEER_OFFSET_UNIT &&
           h->calib_off == RDCH_PEER_CALIB_OFF / RDCH_PEER_OFFSET_UNIT &&
           h->lock_off == RDCH_PEER_LOCK_OFF / RDCH_PEER_OFFSET_UNIT &&
           h->settings_size == RDCH_PEER_SETTINGS_SIZE &&
           h->calib_size == RDCH_PEER_CALIB_SIZE;
}

static void retire_client(void)
{
    if (started) {
        rdch_mod_client_stop();
        started = 0;
    }
    complete = 0;
    lock_state.seq = 1;
}

const struct rdch_peer_lock *rdch_mod_lock_state(void)
{
    return complete && !(lock_state.seq & 1) ? &lock_state : 0;
}

static void read_lock(const volatile struct rdch_peer_block *peer, uint32_t gen)
{
    struct rdch_peer_lock copy;
    unsigned i;

    copy.seq = peer->lock.seq;
    if (copy.seq & 1) return;
    copy.flags = peer->lock.flags;
    copy.source = peer->lock.source;
    for (i = 0; i < sizeof(copy.reserved); ++i)
        copy.reserved[i] = peer->lock.reserved[i];
#ifdef RDCH_MOD_TEST
    rdch_mod_test_lock_copy();
#endif
    if (peer->lock.seq == copy.seq && rdch_mod_peer_import->generation == gen)
        lock_state = copy;
}

static void accept_calibration(void)
{
    unsigned i, j;

    for (i = 0; i < RDCH_PEER_CALIB_COUNT; ++i) {
        const unsigned char *slot = calibration[i];
        for (j = 0; j < RDCH_PEER_CALIB_SLOT_SIZE && !slot[j]; ++j) {}
        if (!lap_fit_set(i, settings + LAP_FIT_NAMES + i * LAP_NAME_SIZE,
                         j == RDCH_PEER_CALIB_SLOT_SIZE ? 0 : slot))
            rdch_mod_record(3, i, 0, 0, 0, 0, 0, 0);
    }
    lap_fits_done();
}

static void read_peer(void)
{
    const volatile struct rdch_mod_peer_slot *slot = rdch_mod_peer_import;
    volatile struct rdch_peer_block *peer;
    uint32_t gen = slot->generation, owner, linear, length;
    uint16_t seq;
    unsigned i, j;
    uint16_t end_seq;

    if (gen != generation) retire_client();
    if (gen & 1) return;
#ifdef RDCH_MOD_TEST
    rdch_mod_test_slot_read();
#endif
    if (slot->signature != RDCH_MOD_PEER_SLOT_SIGNATURE ||
        slot->version != RDCH_MOD_PEER_SLOT_VERSION ||
        slot->size != RDCH_MOD_PEER_SLOT_SIZE) {
        complete = 0;
        return;
    }
    owner = slot->owner;
    linear = slot->linear;
    length = slot->length;
    if (!linear && !length && slot->generation == gen) {
        /* nothing is said: PLATDRV.SYS may load first, and RDCULAP.SYS come later */
        complete = 0;
        return;
    }
    if (owner != RDCULAP_PEER_OWNER || !linear || (linear & 1) ||
        length < RDCH_PEER_BLOCK_SIZE || length > RDCH_PEER_MAX_SIZE ||
        linear > RDCH_MOD_PEER_WINDOW - length || slot->generation != gen) {
        complete = 0;
        return;
    }

    peer = peer_at(linear);
    if (!valid_header(&peer->header)) {
        complete = 0;
        return;
    }
    read_lock(peer, gen);
    seq = peer->settings_seq;
    if ((seq & 1) || (complete && seq == settings_seq)) {
        if (slot->generation != gen) retire_client();
        return;
    }
    for (i = 0; i < sizeof(settings); ++i)
        settings[i] = peer->settings[i];
    for (i = 0; i < RDCH_PEER_CALIB_COUNT; ++i)
        for (j = 0; j < RDCH_PEER_CALIB_SLOT_SIZE; ++j)
            calibration[i][j] = peer->calib[i][j];
#ifdef RDCH_MOD_TEST
    rdch_mod_test_copy();
#endif
    end_seq = peer->settings_seq;
    if (slot->generation != gen) {
        retire_client();
        return;
    }
    if (end_seq != seq) return;
    for (i = 0; i < sizeof(active_settings); ++i)
        active_settings[i] = settings[i];
    accept_calibration();
    settings_seq = seq;
    generation = gen;
    peer_linear = linear;
    if (!complete) lap_screens_owed();
    complete = 1;
    evidence_dirty = 1;
}

/* rdculapis.h. Interrupts off: a real-mode clear or replacement of the block stays out. */
volatile unsigned char *rdch_mod_settings(uint32_t *flags)
{
#ifndef RDCH_MOD_TEST
    *flags = irq_save();
#else
    *flags = 0;
#endif
    if (complete && rdch_mod_peer_import->generation == generation)
        return peer_at(peer_linear)->settings;
    rdch_mod_settings_end(*flags);
    return 0;
}

void rdch_mod_settings_end(uint32_t flags)
{
#ifndef RDCH_MOD_TEST
    irq_restore(flags);
#else
    (void)flags;
#endif
}

/* the BIOS's count of ticks: the platform's milliseconds can run on an assumed rate */
static uint32_t ticks(void)
{
#ifndef RDCH_MOD_TEST
    return *(const volatile uint32_t *)0x46C;
#else
    return rdch_mod_test_ticks;
#endif
}

static void publish_evidence(void)
{
    const volatile struct rdch_mod_peer_slot *slot = rdch_mod_peer_import;
    volatile struct rdch_peer_evidence *out;
    uint16_t seq;
    unsigned i, j;
#ifndef RDCH_MOD_TEST
    u32 flags;
#endif

    if (!complete || !evidence_dirty) return;
#ifndef RDCH_MOD_TEST
    /* Keep a real-mode clear or replacement out of the write-back window. */
    flags = irq_save();
#endif
    if (slot->generation != generation) {
#ifndef RDCH_MOD_TEST
        irq_restore(flags);
#endif
        return;
    }
    out = &peer_at(peer_linear)->evidence;
    seq = (uint16_t)((out->seq + 1U) | 1U);
    out->seq = seq;
    out->count = evidence.count;
    out->snapshot_size = evidence.snapshot_size;
    for (i = 0; i < evidence.count; ++i)
        for (j = 0; j < RDCH_PEER_EVIDENCE_RECORD_SIZE; ++j)
            out->records[i][j] = evidence.records[i][j];
    for (i = 0; i < evidence.snapshot_size; ++i)
        out->snapshot[i] = evidence.snapshot[i];
    out->seq = (uint16_t)(seq + 1U);
    evidence_dirty = 0;
#ifndef RDCH_MOD_TEST
    irq_restore(flags);
#endif
}

unsigned rdch_mod_record(uint32_t a, uint32_t b, uint32_t c, uint32_t d,
                     uint32_t e, uint32_t f, uint32_t g, uint32_t h)
{
    uint32_t words[8];
    unsigned i, j, index = evidence.count;
    if (index == RDCH_PEER_EVIDENCE_COUNT) {
        --index;
        if (evidence_dropped != UINT32_MAX) ++evidence_dropped;
        for (j = 0; j < SNAPSHOT_INDEX; ++j)
            evidence.snapshot[j] = (unsigned char)(evidence_dropped >> (j * 8));
        if (evidence.snapshot[SNAPSHOT_INDEX] == index) {
            evidence.snapshot[SNAPSHOT_INDEX] = SNAPSHOT_NONE;
            evidence.snapshot_size = SNAPSHOT_DATA;
        }
    } else {
        evidence.count++;
    }
    words[0] = a == 2 ? a | ((uint32_t)index << 8) : a;
    words[1] = b;
    words[2] = c;
    words[3] = d;
    words[4] = e;
    words[5] = f;
    words[6] = g;
    words[7] = h;
    for (i = 0; i < 8; ++i)
        for (j = 0; j < 4; ++j)
            evidence.records[index][i * 4 + j] = (unsigned char)(words[i] >> (j * 8));
    evidence_dirty = 1;
    return index;
}

void rdch_mod_snapshot(unsigned index, const unsigned char *src, unsigned size)
{
    unsigned i;
    if (size > sizeof(evidence.snapshot) - SNAPSHOT_DATA)
        size = sizeof(evidence.snapshot) - SNAPSHOT_DATA;
    evidence.snapshot[SNAPSHOT_INDEX] = (unsigned char)index;
    for (i = 0; i < size; ++i) evidence.snapshot[SNAPSHOT_DATA + i] = src[i];
    evidence.snapshot_size = (uint16_t)(SNAPSHOT_DATA + size);
    evidence_dirty = 1;
}

int PLATMOD_CALL rdch_mod_init(void)
{
    const volatile struct rdch_mod_caps *caps = rdch_mod_caps_import;
    if (!caps || !rdch_mod_peer_import || caps->size != RDCH_MOD_CAPS_SIZE ||
        caps->version < RDCH_MOD_CLIENT_FREE_VERSION ||
        (caps->word & RDCH_MOD_CLIENT_FREE_MASK) != RDCH_MOD_CLIENT_FREE_WORD) {
        if (rdch_mod_log_import)
            rdch_mod_log_import("RDCULAPI: the loaded platform driver does not offer what this part needs\n");
        return 1;
    }
    evidence.snapshot_size = SNAPSHOT_DATA;
    evidence.snapshot[SNAPSHOT_INDEX] = SNAPSHOT_NONE;
    return 0;
}

void PLATMOD_CALL rdch_mod_poll(void)
{
    if (suspended || in_poll) return;
    in_poll = 1;
    if (restart) {
        retire_client();
        restart = 0;
    }
    read_peer();
    if (!complete) retire_client();
    if (complete) {
        if (!started) {
            rdch_mod_client_start();
            started = 1;
        }
        lap_screens_poll(ticks());
        rdch_mod_client_poll(active_settings);
        lap_screens_publish();
        publish_evidence();
    }
    in_poll = 0;
}

void PLATMOD_CALL rdch_mod_shutdown(void)
{
    suspended = restart = 1;
}

void PLATMOD_CALL rdch_mod_resume(void)
{
    suspended = 0;
}

static int clamp(int n, int limit)
{
    if (n > limit) return limit;
    if (n < -limit) return -limit;
    return n;
}

void plat_mouse(int x, int y, int dz, int dw, int buttons)
{
    if (!suspended && started)
        rdch_mod_pointer_import(WIN_RING_SRC_MOD_I2C, 0,
            (unsigned short)clamp(x, 32767), (unsigned short)clamp(y, 32767),
            (signed char)clamp(dz, 127), (signed char)clamp(dw, 127),
            (unsigned char)(buttons & 0x1f));
}

void plat_mouse_abs(int x, int y, int dz, int dw, int buttons)
{
    if (!suspended && started)
        rdch_mod_pointer_import(WIN_RING_SRC_MOD_I2C, 1,
            (unsigned short)x, (unsigned short)y, (signed char)clamp(dz, 127),
            (signed char)clamp(dw, 127), (unsigned char)(buttons & 0x1f));
}

void rdch_mod_mouse_abs(unsigned source, int x, int y, int dz, int dw, int buttons)
{
    (void)source;               /* a screen's fit is the engine's (rdculapis.c) */
    plat_mouse_abs(x, y, dz, dw, buttons);
}
