/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Record 0010 slice 2, using the platform 0006 section 4.3 wire protocol. */
#include "core.h"
#include "winring.h"
#include "rdculapg.h"
#include "rdculapy.h"

struct ring_source {
    u8 id, seeded;
    u16 x, y;
    int carry_x, carry_y;
};

struct rdch_ring_counts rdchring_counts;

static struct ring_source sources[RDCH_POINTER_PAD];
static volatile struct win_event_ring *ring;
static unsigned key_head;               /* the first entry whose key has not been looked at */
static unsigned source_count, seq, count, header_size, entry_size, generation;
static int seen_link, polling, suspended, route;
static int logged_unknown, logged_lost;
static u32 lost, lost_log_ms;

void rdchring_reseed(void)
{
    unsigned i;

    for (i = 0; i < source_count; ++i) sources[i].seeded = 0;
}

static void release_sources(void)
{
    rdchring_reseed();
    pointer_release_ring();
}

/* The ring is gone or was begun again: what it had told is not true any more. */
static void release_all(void)
{
    release_sources();
    keys_up();
}

static void attach(const volatile struct rdch_plat_link *link)
{
    seen_link = 1;
    seq = link->link_seq;
    if (ring) release_all();
    ring = 0;
    source_count = 0;
    logged_unknown = logged_lost = 0;
    if (link->state != RDCH_LINK_ATTACHED) return;

    if (link->ring_linear && link->ring_off <= 0x10000UL - WIN_RING_HEADER) {
        ring = (volatile struct win_event_ring *)link->ring_linear;
        count = ring->count;
        header_size = ring->header_size;
        entry_size = ring->entry_size;
        /* Check the segment extent without overflowing the 32-bit product. */
        if (ring->signature == WIN_RING_SIGNATURE && ring->version == WIN_RING_VERSION &&
            header_size >= WIN_RING_HEADER && entry_size >= WIN_RING_ENTRY && count >= 2 &&
            header_size <= 0x10000UL - link->ring_off &&
            count <= (0x10000UL - link->ring_off - header_size) / entry_size &&
            ring->head < count && ring->tail < count) {
            generation = ring->generation;
            ring->head = ring->tail;
            key_head = ring->head;
            lost = 0;
            return;
        }
    }
    ring = 0;
    rdchring_log("DOS ring: invalid attachment\n");
}

static void check_ring(void)
{
    if (ring->signature != WIN_RING_SIGNATURE || ring->version != WIN_RING_VERSION ||
        ring->header_size != header_size || ring->entry_size != entry_size ||
        ring->count != count || ring->head >= count || ring->tail >= count) {
        ring = 0;
        release_all();
        rdchring_log("DOS ring: attachment lost\n");
    } else if ((ring->flags & WIN_RING_RESET) || ring->generation != generation) {
        ring->head = 0;
        ring->tail = 0;
        ring->flags &= ~WIN_RING_RESET;
        generation = ring->generation;
        key_head = 0;
        release_all();
    }
}

int rdchring_baseline(const volatile struct rdch_plat_link *link)
{
    if (!link || suspended || polling) return 0;
    if (!seen_link || link->link_seq != seq) attach(link);
    if (ring) check_ring();
    return ring != 0;
}

static void check_lost(void)
{
    u32 now, observed = ring->lost;

    if (observed == lost) return;
    now = plat_ms();
    if (!logged_lost || now - lost_log_ms >= 1000) {
        rdchring_log("DOS ring: writer dropped entries\n");
        logged_lost = 1;
        lost_log_ms = now;
        lost = observed;
    }
}

/* Return zero when this entry must wait in the ring. */
static int take(const struct win_event_entry *entry)
{
    struct ring_source *source;
    unsigned slot, buttons;
    int dx = 0, dy = 0, dz = 0, nx = 0, ny = 0, absolute;

    switch (entry->kind) {
    case WIN_RING_KEY:
        ++rdchring_counts.keys;
        return 1;
    case WIN_RING_RESYNC:
        break;
    case WIN_RING_REL:
    case WIN_RING_ABS:
        dz = entry->wheel;
        break;
    default:
        ++rdchring_counts.unknown;
        if (!logged_unknown) rdchring_log("DOS ring: unknown entries skipped\n");
        logged_unknown = 1;
        return 1;
    }

    for (slot = 0; slot < source_count; ++slot)
        if (sources[slot].id == entry->source) break;
    if (slot == RDCH_POINTER_PAD) {
        ++rdchring_counts.source_full;
        return 1;
    }

    source = &sources[slot];
    buttons = entry->buttons & 0x1F;
    absolute = entry->kind == WIN_RING_ABS;
    if (route && entry->kind == WIN_RING_REL) {
        dx = (s16)entry->x;
        dy = (s16)entry->y;
    } else if (route == RDCH_POINTER_BIOS && absolute &&
               slot < source_count && source->seeded) {
        nx = (int)entry->x - source->x + source->carry_x;
        ny = (int)entry->y - source->y + source->carry_y;
        dx = nx / 64;
        dy = ny / 64;
    }

    if (route == RDCH_POINTER_MBOX) {
        if (absolute) {
            if (!pointer_absolute_ready(slot, buttons)) return 0;
        } else if (pointer_level_changes(slot, buttons) && !pointer_mailbox_ready()) {
            return 0;
        }
    }
    if (route == RDCH_POINTER_BIOS && (dx || dy || dz || pointer_level_changes(slot, buttons)) &&
        !pointer_ready())
        return 0;

    if (slot == source_count) {
        ++source_count;
        source->id = entry->source;
        source->seeded = 0;
    }
    if (absolute) {
        source->seeded = route == RDCH_POINTER_BIOS;
        source->x = entry->x;
        source->y = entry->y;
        source->carry_x = nx - dx * 64;
        source->carry_y = ny - dy * 64;
    } else if (entry->kind == WIN_RING_RESYNC) {
        if (entry->flags & WIN_RING_ALL_KEYS_UP) ++rdchring_counts.all_keys_up;
        source->seeded = 0;
    }

    if (!route) {
        ++rdchring_counts.no_route;
        pointer_deliver(slot, 0, 0, 0, buttons, 0);
    } else {
        if (absolute && route == RDCH_POINTER_MBOX) pointer_absolute(entry->x, entry->y);
        pointer_deliver(slot, dx, dy, dz, buttons, entry->kind == WIN_RING_REL);
    }
    return 1;
}

static void copy_entry(struct win_event_entry *entry, unsigned at)
{
    const volatile u8 *from = (const volatile u8 *)ring + header_size + at * entry_size;
    unsigned i;

    for (i = 0; i < sizeof(*entry); ++i) ((u8 *)entry)[i] = from[i];
}

/* The keys go ahead of pointer entries that wait for their reader (record 0061, section 4). */
static void take_keys(void)
{
    struct win_event_entry entry;
    unsigned n;

    for (n = 0; n < count && key_head != ring->tail; ++n) {
        copy_entry(&entry, key_head);
        if (entry.kind == WIN_RING_KEY) keys_entry(entry.key, entry.flags);
        else if (entry.kind == WIN_RING_RESYNC && (entry.flags & WIN_RING_ALL_KEYS_UP)) keys_up();
        if (++key_head == count) key_head = 0;
    }
}

void rdchring_keys(const volatile struct rdch_plat_link *link)
{
    if (polling || suspended) return;
    polling = 1;
    if (link && (!seen_link || link->link_seq != seq)) attach(link);
    if (ring) check_ring();
    if (ring) {
        take_keys();
        ring->head = (u16)key_head;
    }
    polling = 0;
}

void rdchring_poll(const volatile struct rdch_plat_link *link)
{
    unsigned n, head;
    int current_route;

    if (polling) {
        ++rdchring_counts.reentry;
        return;
    }
    if (suspended) return;
    polling = 1;
    if (link && (!seen_link || link->link_seq != seq)) attach(link);
    if (ring) check_ring();
    current_route = pointer_route();
    if (current_route != route) {
        route = current_route;
        rdchring_reseed();
    }
    if (ring) {
        check_lost();
        take_keys();
    }
    if (pointer_begin_poll() && ring) {
        head = ring->head;
        for (n = 0; n < count && head != ring->tail; ++n) {
            struct win_event_entry entry;
            copy_entry(&entry, head);
            if (!take(&entry)) break;
            if (++head == count) head = 0;
            ring->head = (u16)head;
        }
    }
    if (ring && (ring->tail + count - ring->head) % count > count / 2) {
        /* Pointer entries nobody takes would keep the writer from putting keys in. */
        ring->head = (u16)key_head;
        release_sources();
    }
    polling = 0;
}

int rdchring_give(const struct win_event_entry *entry)
{
    int taken;

    if (polling || suspended) return 0;
    polling = 1;
    taken = pointer_begin_poll() && take(entry);
    polling = 0;
    return taken;
}

void rdchring_shutdown(void)
{
    suspended = 1;
}

void rdchring_resume(void)
{
    suspended = 0;
}
