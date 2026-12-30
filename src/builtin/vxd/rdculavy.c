/* SPDX-License-Identifier: GPL-2.0-or-later */
/* rdculavy.c - RDCULAP.386: the keys of a keyboard on HID over I2C (design records 0060,
   section 16, and 0061). The device code gives whole keys as set 1; they go to VKD as typed
   on the physical keyboard, by the queue RDCUENH.386 uses for USB keyboards
   (src/win386/rdcuvkbd.c), so that VKD's hot keys, its focus machine and the DOS sessions
   get them as they get the PS/2 keyboard's. Written new in rdc-usb-dos.

   Nothing here logs a key. */
#include "rdcuvkbd.h"

struct crs;
#include "rdculav.h"

extern u32 __cdecl vmm_cur_vm(void);

#define QUEUE 64

/* A machine's control block (VMM.INC): CB_VM_Status, CB_High_Linear. */
#define VM_STATUS(vm) (((const volatile u32 *)(vm))[0])
#define VM_MEMORY(vm) ((volatile u8 *)((const volatile u32 *)(vm))[1])

static u8 bytes[QUEUE];
static RDCU_VKBD keys = { bytes, QUEUE };
static int wanted;
static u8 lights;
static u8 next;                         /* taken from the queue, on its way to VKD */
static int has_next;
#define CALLS 8
static u32 calls[CALLS];                /* the machines VKD was called in and has not come back */
static int forcing;

/* Whether RDCULAP.SYS types a keyboard on I2C, which it is asked to by /I2CKBD alone; else a
   device that can send letters is left as it is. */
void lap_keys_start(int on)
{
    wanted = on;
}

int lap_keys_wanted(void) { return wanted; }
int lap_keys_wait(void) { return keys.queued || has_next; }

/* VKD has a key of ours and has not come back: it shows Windows' own message on Ctrl+Alt+Del
   out of that very call, and waits there for another key. */
int lap_keys_held(void) { return forcing; }

/* Windows ends a machine at the user's word from inside that message: the call goes with it. */
void lap_keys_ended(u32 vm)
{
    int i, left = 0;

    for (i = 0; i < forcing; ++i)
        if (calls[i] != vm) calls[left++] = calls[i];
    forcing = left;
}

/* ---- what the device code asks of its host ---- */

int plat_kbd_wanted(void) { return wanted; }

/* VKD tells nobody what Windows sets on the keyboard itself: a PC's first setting. */
void plat_kbd_typematic(u32 *delay, u32 *rate)
{
    *delay = 500;
    *rate = 30;
}

u8 plat_kbd_leds(void) { return lights; }
void plat_kbd_bound(int delta) { (void)delta; }

/* 1: taken, or not needed. 0: no room, the device code offers the key again. A release always
   has room: the queue keeps it free from the press on. */
int plat_key_admit(const u8 *sc, int n)
{
    unsigned before = keys.queued, code;

    if (n <= 0) return 1;
    if (sc[0] == 0xE1) {
        rdcu_vkbd_queue(&keys, 0, 0, sc, (unsigned)n);
        return keys.queued > before || !before;
    }
    if (n == 4 && sc[1] == 0x46) {      /* Ctrl+Break: a press and its release in one group */
        if (!plat_key_admit(sc, 2)) return 0;
        return plat_key_admit(sc + 2, 2);
    }
    code = sc[n == 4 ? (sc[1] & 0x80 ? 1 : 3) : n - 1];     /* Print Screen has two */
    before = (code & 0x7F) | (sc[0] == 0xE0 ? 0x80 : 0);
    rdcu_vkbd_queue(&keys, 0, (u8)before, sc, (unsigned)n);
    return code & 0x80 || keys.down[0][before >> 3] >> (before & 7) & 1;
}

/* ---- in an event of the System VM, a control message to it, or the timeout ---- */

static unsigned take(u32 focus, const u8 *sc, unsigned count)
{
    (void)focus;                        /* VKD gives them to its focus machine */
    if (has_next) return count;
    next = *sc;
    has_next = 1;
    return 0;
}

/* What waits goes to VKD, in whichever machine runs. A byte leaves the queue
   before VKD is called: another call of this function may come inside that one. */
void lap_keys_send(void)
{
    u32 focus = lap_kbd_owner(), status = focus ? VM_STATUS(focus) : 0;

    if (!rdcu_vkbd_ready(1, focus, status) || forcing == CALLS) return;
    for (;;) {
        u32 machine = vmm_cur_vm();
        u8 code;
        int i;

        rdcu_vkbd_event(&keys, 1, focus, status, take);
        if (!has_next) break;
        code = next;
        has_next = 0;
        calls[forcing++] = machine;
        if (lap_force_keys(&code, 1)) {
            next = code;
            has_next = 1;
        }
        for (i = forcing; i-- && calls[i] != machine; ) ;
        if (i >= 0) {
            while (++i < forcing) calls[i - 1] = calls[i];
            --forcing;
        }
        if (has_next) break;
    }
}

/* In the event alone: this reads a machine's memory, which may not be there. */
void lap_keys_lights(void)
{
    u32 focus = lap_kbd_owner();

    if (wanted && rdcu_vkbd_ready(1, focus, focus ? VM_STATUS(focus) : 0))
        lights = rdcu_vkbd_leds(VM_MEMORY(focus)[0x417]);
}

/* Windows ends: every key is up at VKD, and in the BIOS's words of the System VM too, which
   are DOS's again; VKD may not come to hand the last ones on. */
void lap_keys_leave(u32 vm)
{
    volatile u8 *low = VM_MEMORY(vm);
    int modifiers = 0;
    unsigned i;

    for (i = 0; i < keys.queued + has_next; ++i) {
        unsigned code = i < keys.queued ? bytes[i] : next;

        if (code == 0x9D || code == 0xAA || code == 0xB6 || code == 0xB8) modifiers = 1;
    }
    wanted = 0;
    lap_keys_send();
    if (modifiers) {
        low[0x417] &= 0xF0;
        low[0x418] &= 0xF8;
        low[0x496] &= 0xF3;             /* right Alt, right Ctrl */
    }
}
