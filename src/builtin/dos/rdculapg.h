/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDCHRING_H
#define RDCHRING_H

#include <stddef.h>

#define RDCH_LINK_NONE      0
#define RDCH_LINK_ATTACHED  1
#define RDCH_LINK_REFUSED   2

/* Resident wire layout. Keep the offsets in the assembler include equal. */
struct rdch_plat_link {
    unsigned short state;        /* 0 */
    unsigned short plat_version; /* 2 */
    unsigned long plat_caps;     /* 4 */
    unsigned short refused_opts2; /* 8: platform opts2 on refusal, zero otherwise */
    unsigned short link_seq;     /* 10 */
    unsigned long ring_linear;   /* 12 */
    unsigned short ring_seg;     /* 16 */
    unsigned short ring_off;     /* 18 */
};

typedef char rdch_plat_link_layout[
    sizeof(struct rdch_plat_link) == 20 &&
    offsetof(struct rdch_plat_link, state) == 0 &&
    offsetof(struct rdch_plat_link, plat_version) == 2 &&
    offsetof(struct rdch_plat_link, plat_caps) == 4 &&
    offsetof(struct rdch_plat_link, refused_opts2) == 8 &&
    offsetof(struct rdch_plat_link, link_seq) == 10 &&
    offsetof(struct rdch_plat_link, ring_linear) == 12 &&
    offsetof(struct rdch_plat_link, ring_seg) == 16 &&
    offsetof(struct rdch_plat_link, ring_off) == 18 ? 1 : -1];

struct rdch_ring_counts {
    unsigned long keys, unknown, source_full, no_route, reentry, all_keys_up;
};

extern struct rdch_ring_counts rdchring_counts;

int rdchring_baseline(const volatile struct rdch_plat_link *link);
void rdchring_poll(const volatile struct rdch_plat_link *link);
/* After a stand-down: the ring is read for its keys, its pointer entries are dropped. */
void rdchring_keys(const volatile struct rdch_plat_link *link);
void rdchring_shutdown(void);
/* An entry of a source that is not in the ring (rdculapu.c). Zero: not now, the same again. */
struct win_event_entry;
int rdchring_give(const struct win_event_entry *entry);
void rdchring_resume(void);
void rdchring_reseed(void);
void rdchring_log(const char *message);

/* Slots 0 through 7 are ring sources. The pad has its own slot. */
#define RDCH_POINTER_PAD 8
void pointer_deliver(unsigned slot, int dx, int dy, int dz,
                     unsigned buttons, int accel);

#define RDCH_POINTER_MBOX 1
#define RDCH_POINTER_BIOS 2
/* Winhid mailbox publication awaiting the RDCMOU.DRV latch read. */
#define RDCH_MB_UNREAD 0x80
int pointer_route(void);
int pointer_ready(void);
int pointer_mailbox_ready(void);
int pointer_absolute_ready(unsigned slot, unsigned buttons);
int pointer_begin_poll(void);
int pointer_level_changes(unsigned slot, unsigned buttons);
void pointer_absolute(unsigned x, unsigned y);
void pointer_release_ring(void);

#endif
