/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The event ring's reader in RDCULAP.BIN (src/builtin/dos/rdculapg.c) against the
   pinned platform's writer (evring.c), with the pointer path stubbed. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rdculapg.h"
#include "evring.h"

#define CHECK(x) do { if (!(x)) { \
    fprintf(stderr, "ringread:%d: failed: %s\n", __LINE__, #x); exit(1); } } while (0)

static struct {
    struct win_event_ring h;
    struct win_event_entry entry[WIN_RING_COUNT];
} block;
static struct rdch_plat_link link;

static int route = RDCH_POINTER_MBOX, ready = 1, abs_ready = 1, mb_ready = 1;
static unsigned long now;
static unsigned held, delivered, released, logs, abs_calls;
static int last_dx, last_dy, last_dz, sum_dx, sum_dy, last_accel;
static unsigned last_buttons, abs_x, abs_y;
static char last_log[80];

unsigned long plat_ms(void) { return now; }
/* the keys of the same ring (keys.c tests them) */
void *cb;
unsigned kq_waiting(void) { return 0; }
void kq_key(unsigned char b) { (void)b; }
int kq_all_in(void) { return 1; }
unsigned char inb(unsigned short p) { (void)p; return 0; }
void rdchring_log(const char *m) { ++logs; strncpy(last_log, m, sizeof(last_log) - 1); }
int pointer_route(void) { return route; }
int pointer_ready(void) { return ready; }
int pointer_mailbox_ready(void) { return mb_ready; }
int pointer_absolute_ready(unsigned slot, unsigned buttons) { (void)slot; (void)buttons; return abs_ready; }
int pointer_begin_poll(void) { return 1; }
int pointer_level_changes(unsigned slot, unsigned buttons) { (void)slot; return buttons != held; }
void pointer_absolute(unsigned x, unsigned y) { ++abs_calls; abs_x = x; abs_y = y; }
void pointer_release_ring(void) { ++released; held = 0; }
void pointer_deliver(unsigned slot, int dx, int dy, int dz, unsigned buttons, int accel)
{
    CHECK(slot < RDCH_POINTER_PAD);
    ++delivered;
    last_dx = dx; last_dy = dy; last_dz = dz; last_buttons = held = buttons;
    sum_dx += dx; sum_dy += dy; last_accel = accel;
}

static void rel(int dx, int dy, int wheel, unsigned buttons)
{
    ring_put_pointer(WIN_RING_SRC_MOD_I2C, 0, (unsigned short)dx, (unsigned short)dy,
                     (signed char)wheel, 0, (unsigned char)buttons);
}

static void pos(unsigned x, unsigned y, unsigned buttons)
{
    ring_put_pointer(WIN_RING_SRC_MOD_I2C, 1, (unsigned short)x, (unsigned short)y,
                     0, 0, (unsigned char)buttons);
}

static void poll(void) { rdchring_poll(&link); }

static void attach(void)
{
    ++link.link_seq;
    link.state = RDCH_LINK_ATTACHED;
    link.ring_linear = (unsigned long)&block;
    link.ring_off = 0;
    poll();
}

int main(void)
{
    unsigned n, before, head;

    ring_init(&block.h, WIN_RING_COUNT);

    /* no link: quiet; a bad header: one line, nothing read */
    poll();
    CHECK(!logs && !delivered);
    block.h.signature = 0;
    attach();
    poll();
    CHECK(logs == 1 && !strcmp(last_log, "DOS ring: invalid attachment\n") && !delivered);
    ring_init(&block.h, WIN_RING_COUNT);

    /* what was written before the attach is skipped */
    rel(9, 9, 0, 0);
    attach();
    CHECK(!delivered && block.h.head == block.h.tail);

    /* relative motion, the wheel and a button */
    rel(5, -3, 1, 1);
    poll();
    CHECK(delivered == 1 && last_dx == 5 && last_dy == -3 && last_dz == 1 &&
          last_buttons == 1 && last_accel && block.h.head == block.h.tail);

    /* no room in the BIOS path: the entries wait, then come in order */
    route = RDCH_POINTER_BIOS;
    ready = 0;
    rel(1, 0, 0, 1);
    rel(2, 0, 0, 1);
    head = block.h.head;
    before = delivered;
    poll();
    CHECK(delivered == before && block.h.head == head);
    ready = 1;
    sum_dx = 0;
    poll();
    CHECK(delivered == before + 2 && sum_dx == 3 && last_dx == 2);

    /* a position in the BIOS path: the first seeds, then 64 units a count, the rest kept */
    pos(1000, 1000, 1);
    poll();
    CHECK(!last_dx && !last_dy);
    sum_dx = sum_dy = 0;
    pos(1032, 1000, 1);
    pos(1064, 872, 1);
    poll();
    CHECK(sum_dx == 1 && sum_dy == -2 && !last_accel);

    /* a position in the mailbox path, held while the last one is not read */
    route = RDCH_POINTER_MBOX;
    abs_ready = 0;
    pos(30000, 20000, 1);
    before = delivered;
    poll();
    CHECK(delivered == before && !abs_calls);
    abs_ready = 1;
    poll();
    CHECK(delivered == before + 1 && abs_calls == 1 && abs_x == 30000 && abs_y == 20000);

    /* a lost entry is named once a second */
    mb_ready = 0;
    logs = 0;
    for (n = 0; n < WIN_RING_COUNT + 4; n++) rel(1, 1, 0, n & 1);
    CHECK(block.h.lost);
    now = 5000;
    poll();
    CHECK(logs == 1 && !strcmp(last_log, "DOS ring: writer dropped entries\n"));
    ++block.h.lost;
    now = 5500;
    poll();
    CHECK(logs == 1);
    now = 6000;
    poll();
    CHECK(logs == 2);
    mb_ready = 1;

    /* the return from Windows: the holds are released, the ring starts again */
    before = released;
    ring_resume();
    poll();
    CHECK(released == before + 1 && !(block.h.flags & WIN_RING_RESET) &&
          !block.h.head && !block.h.tail);
    ring_tick();
    delivered = 0;
    poll();
    CHECK(delivered == 1 && !last_buttons);

    /* stopped: nothing is read until the resume */
    rdchring_shutdown();
    rel(4, 4, 0, 0);
    delivered = 0;
    poll();
    CHECK(!delivered);
    rdchring_resume();
    poll();
    CHECK(delivered == 1 && last_dx == 4);

    /* the platform goes: the holds are released, nothing more is read */
    before = released;
    ++link.link_seq;
    link.state = RDCH_LINK_NONE;
    poll();
    rel(7, 7, 0, 0);
    delivered = 0;
    poll();
    CHECK(released == before + 1 && !delivered && !rdchring_baseline(&link));

    printf("event ring reader: passed\n");
    return 0;
}
