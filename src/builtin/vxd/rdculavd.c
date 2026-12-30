/* SPDX-License-Identifier: GPL-2.0-or-later */
/* rdculavd.c - RDCULAP.386: the pad in a DOS session (design record 0060, section 10).
   Adapted from rdc-winhid's src/vxd/s4dos.c (docs/legal-provenance.md); the mouse block of
   RDCUDOS.SYS is new.

   VKD answers the pointing device BIOS calls of every virtual machine and keeps each
   machine's handler, without a word to the device. This file keeps its own copy of that
   state, so the calls still go on to VKD, and calls the handler of the machine that owns
   the mouse with the packets this driver made from the pad. A machine without a handler
   gets the report in RDCUDOS.SYS's mouse block, for its INT 33h. */
#include "ps2vxd.h"
#include "vxdhost.h"
#include "usb.h"
#include "rdculav.h"

#define DOS_QUEUE 16
#define DOS_BURST 32            /* handler calls in one event */
#define PACKET_STEP 255         /* nine-bit deltas */

struct dos_step {
    int dx, dy;
    unsigned buttons;
};

struct dos_vm {
    u16 seg, off;
    unsigned enabled;
    unsigned head, count, level;    /* level: buttons of the last step queued */
    u32 event;                      /* asked for and not begun */
    unsigned running;               /* begun: it asks for the next itself */
    struct dos_step queue[DOS_QUEUE];
};

extern u32 __cdecl lap_cb_alloc(u32 size);
extern u32 __cdecl lap_queue_dos_event(u32 vm);
extern void __cdecl lap_call_dos(u32 seg, u32 off, struct crs *client, const u16 *words);

/* RDCUDOS.SYS's mouse block, layout 1 (record 0006, section 3; src/win386/rdcuvmou.h). Its
   writers are this file and RDCUENH.386, both in events, so that neither interrupts the
   other. */
struct mouse_block {
    u16 flags, wheel_control;
    s16 dx, dy;
    s8 wheel;
    u8 buttons, sequence, events;
    u16 x, y;
};
#ifndef LAP_LINEAR
#define LAP_LINEAR(vm, at) ((void *)(*(u32 *)((vm) + 4) + (at)))        /* CB_High_Linear */
#endif
static u32 block_at;            /* its linear address in a machine, 0: none */
static unsigned block_buttons;  /* the bits this driver holds there */

static u32 area;                /* offset in each VM control block, 0: none */
static u32 waiting;             /* a machine whose steps got no event */

static struct dos_vm *state(u32 vm)
{
    return (struct dos_vm *)(vm + area);
}

static void schedule(u32 vm, struct dos_vm *dos)
{
    if (!dos->count || dos->event || dos->running) return;
    dos->event = lap_queue_dos_event(vm);
    if (!dos->event) waiting = vm;
}

/* The poll's part: another try for a machine that gets no further report. */
int lap_dos_waits(void)
{
    u32 flags = irq_save(), vm = waiting;

    waiting = 0;
    if (vm) schedule(vm, state(vm));
    irq_restore(flags);
    return waiting != 0;
}

int lap_dos_init(void)
{
    area = lap_cb_alloc(sizeof(struct dos_vm));
    return area != 0;
}

void lap_dos_create(u32 vm)
{
    if (area) memset(state(vm), 0, sizeof(struct dos_vm));
}

void lap_dos_end(u32 vm)
{
    struct dos_vm *dos;
    u32 flags;

    if (!area) return;
    flags = irq_save();
    dos = state(vm);
    dos->seg = dos->off = 0;
    dos->enabled = dos->count = 0;
    if (dos->event) vmm_cancel_priority_event(dos->event, vm);
    dos->event = 0;
    if (waiting == vm) waiting = 0;
    irq_restore(flags);
}

/* A program may take its handler away and leave the device enabled. */
static void to_int33(u32 vm, int dx, int dy, int dz, unsigned buttons);
static int listens(const struct dos_vm *dos)
{
    return dos->enabled && (dos->seg || dos->off);
}

/* The state changes VKD makes for the same calls. */
void lap_dos_bios_call(u32 vm, const struct crs *client)
{
    unsigned bh = (u8)(client->ebx >> 8);
    struct dos_vm *dos;
    u32 flags;
    int before;

    if (!area || (u8)(client->eax >> 8) != 0xC2) return;
    flags = irq_save();
    dos = state(vm);
    before = listens(dos);
    switch ((u8)client->eax) {
    case 0:
        if (!bh) dos->enabled = 0;
        else if (bh == 1 && (dos->seg || dos->off)) dos->enabled = 1;
        break;
    case 1:
    case 5:
        dos->seg = dos->off = 0;
        dos->enabled = 0;
        break;
    case 7:
        if (dos->seg != (u16)client->es || dos->off != (u16)client->ebx)
            dos->count = dos->level = 0;        /* another handler: nothing of the old one's */
        dos->seg = (u16)client->es;
        dos->off = (u16)client->ebx;
        break;
    }
    if (!listens(dos)) dos->count = dos->level = 0;
    else if (!before) to_int33(vm, 0, 0, 0, 0);         /* the way changes: no button is left */
    irq_restore(flags);
}

/* RDCUDOS.SYS's public block (record 0007) by its installation answer: the mouse block is
   served in Windows only while RDCUENH.386 runs. */
void lap_dos_find_int33(u16 segment, u16 offset)
{
    const u8 *b;

    block_at = 0;
    if (!segment) return;
    b = (const u8 *)LAP_LINEAR(vmm_sys_vm(), ((u32)segment << 4) + offset);
    /* RDCB of this interface, whole, and the mouse block in the driver's own segment */
    if ((u32)offset + 20 > 0x10000UL || *(const u32 *)b != 0x42434452UL || b[5] != 0 ||
        *(const u16 *)(b + 6) < 20 || *(const u16 *)(b + 12) != 1 ||
        *(const u16 *)(b + 10) < 20 || (u32)offset + *(const u16 *)(b + 10) + sizeof(struct mouse_block) > 0x10000UL) return;
    block_at = ((u32)segment << 4) + offset + *(const u16 *)(b + 10);
}

static int add(int a, int b, int limit)
{
    a += b;
    return a > limit ? limit : a < -limit ? -limit : a;
}

static void to_int33(u32 vm, int dx, int dy, int dz, unsigned buttons)
{
    volatile struct mouse_block *b;
    unsigned presses = buttons & ~block_buttons;

    if (!block_at || (!dx && !dy && !dz && buttons == block_buttons)) return;
    b = (volatile struct mouse_block *)LAP_LINEAR(vm, block_at);
    b->dx = (s16)add(b->dx, dx, 32000);
    b->dy = (s16)add(b->dy, dy, 32000);
    b->wheel = (s8)add(b->wheel, dz, 127);
    b->events |= (u8)((presses & 7) << 4 | (presses & 0x18) >> 2);
    b->buttons = (u8)((b->buttons & ~block_buttons) | buttons);
    block_buttons = buttons;
    ++b->sequence;
}

/* dx, dy, dz 0 and no buttons: the machine loses the mouse. */
void lap_dos_post(u32 vm, int dx, int dy, int dz, unsigned buttons)
{
    struct dos_vm *dos;
    struct dos_step *step;
    u32 flags;

    if (!area) return;
    flags = irq_save();
    dos = state(vm);
    if (!listens(dos)) {
        to_int33(vm, dx, dy, dz, buttons & 0x1F);
        goto done;
    }
    buttons &= 7;
    if (!dx && !dy && buttons == dos->level) goto send;
    step = dos->count ? &dos->queue[(dos->head + dos->count - 1) % DOS_QUEUE] : 0;
    if (step && (step->buttons == buttons || dos->count == DOS_QUEUE)) {
        /* Same buttons, or a full queue: the last step takes the motion,
           and the final level is never lost. */
        step->dx += dx;
        step->dy += dy;
        step->buttons = buttons;
    } else {
        step = &dos->queue[(dos->head + dos->count) % DOS_QUEUE];
        step->dx = dx;
        step->dy = dy;
        step->buttons = buttons;
        ++dos->count;
    }
    dos->level = buttons;
send:
    schedule(vm, dos);
done:
    irq_restore(flags);
}

static int take(int *left)
{
    int part = *left > PACKET_STEP ? PACKET_STEP : *left < -PACKET_STEP ? -PACKET_STEP : *left;
    *left -= part;
    return part;
}

void __cdecl lap_dos_event(u32 vm, struct crs *client)
{
    struct dos_vm *dos = state(vm);
    struct dos_step *step;
    struct crs saved;
    unsigned calls;
    u32 flags;
    u16 words[4], seg, off;
    int x, y;

    dos->event = 0;                     /* begun: a machine that ends meanwhile must not cancel it */
    dos->running = 1;
    for (calls = 0; calls < DOS_BURST; ++calls) {
        flags = irq_save();
        if (!dos->count || !listens(dos)) {
            dos->count = 0;
            break;
        }
        step = &dos->queue[dos->head];
        x = take(&step->dx);
        y = -take(&step->dy);           /* the packet's Y grows upwards */
        words[0] = (u16)(8 | step->buttons | (x < 0 ? 0x10 : 0) | (y < 0 ? 0x20 : 0));
        words[1] = (u8)x;
        words[2] = (u8)y;
        words[3] = 0;
        if (!step->dx && !step->dy) {
            dos->head = (dos->head + 1) % DOS_QUEUE;
            --dos->count;
        }
        seg = dos->seg;
        off = dos->off;
        irq_restore(flags);
        /* Nested, with the machine's interrupts off, as the BIOS calls it. */
        vmm_save_client(&saved, client);
        lap_call_dos(seg, off, client, words);
        vmm_restore_client(&saved, client);
    }
    if (calls == DOS_BURST) flags = irq_save();
    dos->running = 0;
    schedule(vm, dos);
    if (waiting) lap_dos_wake();
    irq_restore(flags);
}
