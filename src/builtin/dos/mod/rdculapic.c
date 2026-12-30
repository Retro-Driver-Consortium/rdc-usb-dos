/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "usb.h"
#include "i2cif.h"
#include "hidi2c.h"
#include "rdchi2c.h"
#include "rdculapis.h"
#include "winring.h"
#include "vxddiag.h"

extern void *(PLATMOD_CALL *rdch_mod_alloc_import)(u32);
extern void (PLATMOD_CALL *rdch_mod_free_import)(void *);
extern void (PLATMOD_CALL *rdch_mod_delay_import)(u32);
extern u32 (PLATMOD_CALL *rdch_mod_ms_import)(void);
extern const struct i2c_bus_if *rdch_mod_bus_import;

#define MOD_POOL_LIMIT 16384UL
#define MOD_BLOCK_OVERHEAD 80UL
#define MOD_PLATFORM_OVERHEAD 64UL

static u32 pool_used;
static int pool_warned;

void *kmalloc(u32 size)
{
    u32 charge, *block;
    if (size <= MOD_POOL_LIMIT - MOD_BLOCK_OVERHEAD) {
        charge = ((size + 15UL) & ~15UL) + MOD_BLOCK_OVERHEAD;
        if (charge <= MOD_POOL_LIMIT - pool_used) {
            /* The platform keeps a 16-byte header and can absorb a
               tail of up to 48 bytes into the same allocation. */
            block = rdch_mod_alloc_import(charge - MOD_PLATFORM_OVERHEAD);
            if (!block) return NULL;
            *block = charge;
            pool_used += charge;
            return block + 4;
        }
    }
    if (!pool_warned) {
        rdch_mod_log_import("RDCULAPI: out of its reserved memory\n");
        pool_warned = 1;
    }
    return NULL;
}

void kfree(void *p)
{
    u32 *block = p;
    lap_screen_gone(p);
    if (block) {
        block -= 4;
        pool_used -= *block;
        rdch_mod_free_import(block);
    }
}

void mdelay(u32 ms) { rdch_mod_delay_import(ms); }
u32 plat_ms(void) { return rdch_mod_ms_import(); }

/* The keyboard (design record 0061). RDCULAP.BIN's bytes in the settings are its
   rdculapy.h's KY_SET_KEYS and KY_SET_RESUMES. */
static const unsigned char *kept;
static unsigned char resumes;

int plat_kbd_wanted(void) { return kept && (kept[6] & 1); }

/* INT 16h AX=0305h's codes, as the keyboard's F3h takes them. */
void plat_kbd_typematic(u32 *delay, u32 *rate)
{
    unsigned r = kept ? kept[6] >> 3 : 0;

    *delay = 250UL * ((kept ? kept[6] >> 1 & 3U : 1U) + 1);
    *rate = 240UL / ((8U + (r & 7)) << (r >> 3 & 3));
}

u8 plat_kbd_leds(void)
{
    const struct rdch_peer_lock *lock = rdch_mod_lock_state();
    unsigned f = lock ? lock->flags : 0;        /* the BIOS's: Scroll, Num, Caps */

    return (u8)((f >> 1 & 3) | (f & 1) << 2);   /* HID's: Num, Caps, Scroll */
}

void plat_kbd_bound(int delta) { (void)delta; }

/* A whole key: 1 to 6 bytes of set 1. The ring's service cannot refuse; what a full ring
   loses is followed by its word that all keys are up. */
int plat_key_admit(const u8 *sc, int n)
{
    int i;
    unsigned char flags = 0;

    if (sc[0] == 0xE1) {
        rdch_mod_key_import(WIN_RING_SRC_MOD_I2C, 0xE11D, 0);           /* Pause */
        return 1;
    }
    for (i = 0; i < n; i++) {
        if (sc[i] == 0xE0) {
            flags = WIN_RING_KEY_EXTENDED;
            continue;
        }
        rdch_mod_key_import(WIN_RING_SRC_MOD_I2C, (unsigned short)(sc[i] & 0x7F),
                            (unsigned char)(flags | (sc[i] & 0x80 ? WIN_RING_KEY_BREAK : 0)));
        flags = 0;
    }
    return 1;
}

#define MOD_OWNERS 9
enum owner_state { OWNER_GONE, OWNER_SUSPENDED, OWNER_STARTED };
enum owner_detach { DETACH_NONE, DETACH_NO_HW, DETACH_HW };
struct mod_owner {
    u32 id;
    enum owner_state desired, applied;
    enum owner_detach pending_detach;
    int used;
};

static struct mod_owner mod_owners[MOD_OWNERS];
static const struct i2c_client *shared_client;
static int platform_stopped;

static void owner_notice(u32 id, enum owner_state state, enum owner_detach detach)
{
    unsigned i, free_slot = MOD_OWNERS;
    for (i = 0; i < MOD_OWNERS; ++i) {
        if (mod_owners[i].used && mod_owners[i].id == id) {
            /* The first detach retires the instance held by the shared client. */
            if (!mod_owners[i].pending_detach)
                mod_owners[i].pending_detach = detach;
            mod_owners[i].desired = state;
            return;
        }
        if (!mod_owners[i].used && free_slot == MOD_OWNERS) free_slot = i;
    }
    if (state == OWNER_GONE || free_slot == MOD_OWNERS) return;
    mod_owners[free_slot].id = id;
    mod_owners[free_slot].desired = state;
    mod_owners[free_slot].used = 1;
}

static void owner_attach(u32 id)
{
    platform_stopped = 0;
    owner_notice(id, OWNER_STARTED, DETACH_NONE);
}
static void owner_detach(u32 id, int hw)
{
    owner_notice(id, OWNER_GONE, hw ? DETACH_HW : DETACH_NO_HW);
}
static void owner_suspend(u32 id) { owner_notice(id, OWNER_SUSPENDED, DETACH_NONE); }
static void owner_resume(u32 id)
{
    platform_stopped = 0;
    owner_notice(id, OWNER_STARTED, DETACH_NONE);
}
static void owner_shutdown(void) { platform_stopped = 1; }

/* The loader pins and registers this identity, and replays owners into it. */
const struct i2c_client rdch_mod_loader_client = {
    owner_attach, owner_detach, owner_suspend, owner_resume, owner_shutdown
};

static int valid_bus(void)
{
    const volatile struct i2c_bus_if *bus = rdch_mod_bus_import;
    return bus && bus->version == I2C_IF_VERSION && bus->size >= sizeof(*bus);
}

static int bus_addref(u32 owner, const struct i2c_client *client)
{
    (void)client;
    if (!valid_bus()) return I2C_IF_NOT_READY;
    if (owner == I2C_IF_IMAGE) return 0;
    if (!rdch_mod_bus_import->addref) return I2C_IF_NOT_READY;
    return rdch_mod_bus_import->addref(owner, &rdch_mod_loader_client);
}

static void bus_release(u32 owner, const struct i2c_client *client)
{
    (void)client;
    if (client == shared_client && owner == I2C_IF_IMAGE) shared_client = NULL;
    if (owner != I2C_IF_IMAGE && valid_bus() && rdch_mod_bus_import->release)
        rdch_mod_bus_import->release(owner, &rdch_mod_loader_client);
}

static void bus_inventory(struct i2c_inventory_entry *entries, int max, u32 owner,
                          int *total, int *complete)
{
    *total = *complete = 0;
    if (valid_bus() && rdch_mod_bus_import->inventory)
        rdch_mod_bus_import->inventory(entries, max, owner, total, complete);
    if (*total < 0) *total = *complete = 0;
}

static i2c_handle bus_open(const char *path, u32 owner)
{
    if (!valid_bus() || !rdch_mod_bus_import->open_bus) return 0;
    return rdch_mod_bus_import->open_bus(path, owner);
}

static int bus_xfer(i2c_handle bus, int addr, const u8 *w, int wn, u8 *r, int rn)
{
    int result, bad;

    if (!valid_bus() || !rdch_mod_bus_import->xfer) return I2C_IF_NOT_READY;
    result = rdch_mod_bus_import->xfer(bus, addr, w, wn, r, rn);
    bad = result != 0 || (!wn && rn > 2 && lap_length_bad(r, (unsigned)rn));
    lap_screen_moved((uint32_t)bus, (unsigned)addr, bad);
    return result;
}

static int bus_gpio(const char *path, u16 pin)
{
    if (!valid_bus() || !rdch_mod_bus_import->gpio_get) return I2C_IF_NOT_READY;
    return rdch_mod_bus_import->gpio_get(path, pin);
}

static int bus_register(const struct i2c_client *client)
{
    shared_client = client;
    return 0;
}

static const struct i2c_bus_if module_bus = {
    sizeof(module_bus), I2C_IF_VERSION, bus_addref, bus_release, bus_inventory,
    bus_open, bus_xfer, bus_gpio, NULL, bus_register, NULL
};

void rdch_mod_client_start(void)
{
    /* Registration and owner replay into the shared client happen at poll. */
}

static void replay_detach(struct mod_owner *o)
{
    enum owner_detach detach = o->pending_detach;
    if (!detach) return;
    o->pending_detach = DETACH_NONE;
    if (o->applied != OWNER_GONE) {
        o->applied = OWNER_GONE;
        shared_client->detach(o->id, detach == DETACH_HW);
    }
}

void rdch_mod_client_stop(void)
{
    unsigned i;
    for (i = 0; i < MOD_OWNERS; ++i) {
        struct mod_owner *o = &mod_owners[i];
        replay_detach(o);
        o->applied = OWNER_GONE;
        if (o->desired == OWNER_GONE) o->used = 0;
    }
    hid_i2c_stop();
}

void rdch_mod_client_poll(const unsigned char *settings)
{
    unsigned i;
    int disabled = (settings[3] & (OPT_NOI2C >> 24)) != 0;

    kept = settings;
    if (disabled || platform_stopped || !valid_bus()) {
        if (shared_client) rdch_mod_client_stop();
        return;
    }
    if (!shared_client) {
        if (hid_i2c_connect(&module_bus, rdch_mod_caps_import->version)) return;
        hid_i2c_core_start();
    }
    for (i = 0; i < MOD_OWNERS; ++i) {
        struct mod_owner *o = &mod_owners[i];
        if (!o->used) continue;
        replay_detach(o);
        if (o->desired == OWNER_GONE) {
            o->used = 0;
            continue;
        }
        if (o->applied == o->desired) continue;
        switch (o->desired) {
        case OWNER_GONE:
            break;
        case OWNER_SUSPENDED:
            if (o->applied == OWNER_GONE) continue;
            shared_client->suspend(o->id);
            break;
        case OWNER_STARTED:
            if (o->applied == OWNER_GONE) {
                shared_client->attach(o->id);
                if (!rdch_mod_owner_held(o->id)) continue;
            } else shared_client->resume(o->id);
            break;
        }
        o->applied = o->desired;
    }
    if (resumes != settings[7]) {
        resumes = settings[7];
        hid_i2c_again();
    }
    hid_i2c_discover();
    hid_i2c_poll();
    ptp_tick();
}

/* The touch engine's settings. No key is typed here: the gestures that are key strokes, the
   zoom and those of three and four fingers, are off, and a key event is dropped. */
long vxd_touch_config(const char *name, long dflt, int *found)
{
    *found = !tw_stricmp(name, "TouchPinchZoom") || !tw_stricmp(name, "TouchMultiFinger");
    return *found ? 0 : dflt;
}
void plat_key(const u8 *sc, int n) { (void)sc; (void)n; }

#ifndef RDCH_MOD_TEST
/* The platform utility object brings its private 16 KiB log ring with it. */
void *memset(void *dst, int value, u32 size)
{
    u8 *p = dst;
    while (size--) *p++ = (u8)value;
    return dst;
}

void *memcpy(void *dst, const void *src, u32 size)
{
    u8 *d = dst;
    const u8 *s = src;
    while (size--) *d++ = *s++;
    return dst;
}

void strlcpy(char *dst, const char *src, u32 size)
{
    if (!size) return;
    while (--size && *src) *dst++ = *src++;
    *dst = 0;
}

int strncmp(const char *a, const char *b, u32 size)
{
    while (size--) {
        if (*a != *b) return (u8)*a - (u8)*b;
        if (!*a) break;
        ++a;
        ++b;
    }
    return 0;
}
#endif
