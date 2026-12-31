/* rdcuhid.c - RDCUCORE.BIN: the host side of rdc-usb-function-drivers' HID core
   on DOS (design record 0003).

   Written new in rdc-usb-dos; not from WINUSB. The HID core (its src/basic/hid,
   its design record 0005, section 4) is built unmodified from the checkout
   src/dos/class.commit names. What is here: its class row registered before
   UsbInit; the two calls it makes upward, OsKbdInput (each key event to the
   body's translation, rdcukey.c, whose bytes go to the keyboard controller's
   queue, rdcukq.c) and OsMouseInput (to WINUSB's plat_mouse and plat_mouse_abs
   in rdcukq.c, record 0003, section 6); the lock keys' state, as the
   BIOS keeps it, given to the core for the keyboards' lights when it changes;
   the figures.

   The key events are paced (record 0003, section 3, change 8): this host is
   polled, so two reports of a keyboard can be read in one call, and their
   bytes would then reach the BIOS a millisecond apart, which no keyboard does;
   MS-DOS's EDIT was read to stop taking keys after Alt and F pressed that way.
   A key event is handed on at once only when KEY_GAP_MS have passed since the
   one before it; otherwise it waits in a ring, one event handed on a timer
   call once the gap has passed.

   A sender of machine speed (a barcode scanner) is faster than that: 60 keys a
   second are 120 events, and a timer call comes each 8 ms at best. From
   KEY_BURST waiting events on, more than any chord of a hand has, they are
   handed on as fast as they come, but no more than the BIOS's buffer can take,
   while a program reads it: what is written past its 15 keys is lost. Nothing is dropped here: a
   full ring hands on its oldest event for each new one. */
/* on the contract (record 0002, section 4.47.3): the HID glue's contract form
   (rdcuhdsg.h), its row registered with the class binding, and this host's
   names for the seam's log (rdcuosn.h) */
#include "rdcuhost.h"
#include "rdcucpu.h"
#include "rdcuhdsg.h"
#include "rdcuosn.h"
#include "rdcutest.h"
#include "rdcukey.h"
#include "rdcuspd.h"

#define KEY_GAP_MS      8       /* between two key events handed on; a test figure (record 0003, question K7) */
#define KEY_RING        256
#define KEY_BURST       16      /* this many waiting are a machine's: below, and down to it, the gap above holds */
#define KEY_BURST_MS    3       /* of a burst, one event for each so many ms since the last */
#define KEY_BURST_CALL  8       /* and at most so many in one timer call */
#define KEY_BURST_ROOM  5       /* the BIOS's buffer keeps so many free: four for another keyboard's keys, and one
                                   for the byte that may be in the keyboard controller */
#define KEY_IDLE_MS     500     /* the buffer not read that long: its program does not read, and the gap above holds,
                                   so that Ctrl+Alt+Del behind a burst is not kept */

static struct {
    u32 registered;
    u32 makes, breaks;          /* key events from the core */
    u32 mouse;                  /* pointer events from the core */
    u32 mouse_abs;              /* of them, absolute positions */
    u32 led_sets;               /* changes of the lock state given to the core */
    u32 leds;                   /* the state last given, 0xFF none yet */
    u32 waited, wait_max;       /* key events that waited for the gap, and the most waiting at once */
    u32 overrun;                /* times the ring was full and its oldest event handed on at once */
    u32 tm_seq;                 /* record 0003, section 3.2: the shell's count of INT 16h AX=0305h last taken */
} h = { 0, 0, 0, 0, 0, 0, 0xFF, 0, 0, 0, 0 };

static struct { u16 usage; u16 brk; } ring[KEY_RING];
static u32 ring_head, ring_tail;    /* head: the next to hand on */
static u32 last_out_ms, any_out;
static int bursting;                /* from KEY_BURST waiting events until none waits */
static u32 bios_read, bios_ms;      /* where the BIOS's buffer was last read, and since when */
static int key_event_logged;
static int external_pointer;

static void key_out(u32 usage, int brk)
{
    rdcu_key_event(usage, brk);
    last_out_ms = rdcu_ms();
    any_out = 1;
}

static int gap_passed(void)
{
    return !any_out || rdcu_ms() - last_out_ms >= KEY_GAP_MS;
}

static void ring_out(void)
{
    key_out(ring[ring_head].usage, ring[ring_head].brk);
    ring_head = (ring_head + 1) % KEY_RING;
    if (ring_head == ring_tail) bursting = 0;   /* the next key is a hand's again */
}

static void key_in(u32 usage, int brk)
{
    u32 n = (ring_tail - ring_head + KEY_RING) % KEY_RING;
    if (n == 0 && gap_passed()) {
        key_out(usage, brk);
        return;
    }
    if (n == KEY_RING - 1) {            /* full: one out for one in, in order, nothing dropped */
        u32 last = last_out_ms;
        h.overrun++;
        ring_out();
        last_out_ms = last;             /* the timer's pace goes on beside it, or a full ring would stay full */
        n--;
    }
    ring[ring_tail].usage = (u16)usage;
    ring[ring_tail].brk = (u16)brk;
    ring_tail = (ring_tail + 1) % KEY_RING;
    h.waited++;
    if (n + 1 > h.wait_max) h.wait_max = n + 1;
}

/* a burst's next event may go: a release takes no place in the BIOS's buffer, and one held back
   would leave its key, a Shift perhaps, down for another keyboard's */
static int burst_may(u32 room)
{
    return room > KEY_BURST_ROOM || ring[ring_head].brk;
}

/* one timer call's waiting events */
static void ring_timer(void)
{
    u32 n = (ring_tail - ring_head + KEY_RING) % KEY_RING, room, read, k, now = rdcu_ms();
    if (n >= KEY_BURST) bursting = 1;
    if (!bursting) {
        if (n && gap_passed()) ring_out();      /* one waiting key event a call */
        bios_ms = now;                          /* a burst begins with its program taken to read */
        return;
    }
    room = rdcu_kq_room(&read);
    if (read != bios_read || room >= KEY_BURST_ROOM + 1) {
        bios_read = read;
        bios_ms = now;
    } else if (now - bios_ms >= KEY_IDLE_MS) {
        if (gap_passed()) ring_out();
        return;
    }
    if (n < KEY_BURST) {                        /* its end, at the gap again */
        if (gap_passed() && burst_may(room)) ring_out();
        return;
    }
    k = (now - last_out_ms) / KEY_BURST_MS;
    if (k > KEY_BURST_CALL) k = KEY_BURST_CALL;
    if (k > n - (KEY_BURST - 1)) k = n - (KEY_BURST - 1);
    for (; k && burst_may(room); k--) {
        if (!ring[ring_head].brk) room--;
        ring_out();
    }
}

/* Deferred context (a report's completion, the core's typematic tick) and the
   worker (a detach releasing the keys held): both inside one call of the image,
   interrupts off. */
void OsKbdInput(const USB_KEY_EVENT *Events, ULONG Count)
{
    ULONG i;
    if (Count && !key_event_logged) {
        key_event_logged = 1;
        /* DRAFT wording for the maintainers. */
        UsbLog(LOG_INFO, "dos: hid: a key event arrived from a keyboard\n");
    }
    for (i = 0; i < Count; i++) {
        int brk = (Events[i].Flags & UKEY_BREAK) != 0;
        if (brk) h.breaks++;
        else h.makes++;
        key_in(Events[i].Usage, brk);
    }
}

/* A pointer event of the core (record 0003, section 6): the buttons kept from
   its transitions, in WINUSB's order (left 1, right 2, middle 4, fourth 8,
   fifth 16), the wheel in notches, positive away from the user; relative
   motion to plat_mouse, an absolute position (0..65535) to plat_mouse_abs
   (rdcukq.c, WINUSB's lines). */
static u32 mbuttons;

void OsMouseInput(const USB_MOUSE_EVENT *Event)
{
    USHORT f = Event->ButtonFlags;
    int dz = (f & UMOU_WHEEL) ? Event->Wheel : 0;
    if (f & UMOU_LEFT_DOWN) mbuttons |= 1;
    if (f & UMOU_LEFT_UP) mbuttons &= ~1UL;
    if (f & UMOU_RIGHT_DOWN) mbuttons |= 2;
    if (f & UMOU_RIGHT_UP) mbuttons &= ~2UL;
    if (f & UMOU_MIDDLE_DOWN) mbuttons |= 4;
    if (f & UMOU_MIDDLE_UP) mbuttons &= ~4UL;
    if (f & UMOU_B4_DOWN) mbuttons |= 8;
    if (f & UMOU_B4_UP) mbuttons &= ~8UL;
    if (f & UMOU_B5_DOWN) mbuttons |= 16;
    if (f & UMOU_B5_UP) mbuttons &= ~16UL;
    h.mouse++;
    if (Event->Absolute) {
        h.mouse_abs++;
        plat_mouse_abs((int)Event->X, (int)Event->Y, dz, Event->Pan, (int)mbuttons);
    } else {
        plat_mouse((int)Event->X, (int)Event->Y, dz, Event->Pan, (int)mbuttons);
    }
}

void rdcu_hid_init(const struct rdcu_params *p)
{
    key_event_logged = 0;
    rdcu_kq_init(p->kq_lin);
    external_pointer = p->mode == RDCU_MODE_DOS && p->ptr_lin != 0;
    rdcu_ptr_init(external_pointer ? p->ptr_lin : 0);
    rdcu_mspeed = (u8)p->mspeed;        /* /SPEED:n, as the shell read it (record 0003, section 6.2) */
}

/* the worker, before UsbInit. With /NOHID the class row is not registered, so
   no keyboard, mouse or tablet is bound: WINUSB's hid_probe refuses each device
   at the same switch (its hid.c 432; record 0003, section 6.3). */
void rdcu_hid_register(void)
{
    if (rdcu_mspeed)
        UsbLog(LOG_INFO, "dos: hid: /SPEED: pointer speed %u percent\n", (u32)rdcu_mspeed * 2);
    if (rdcu_opts & OPT_NOHID) {
        rdcu_log("dos: hid: /NOHID: USB keyboards and mice are not driven\n");
        return;
    }
    if (rdcu_opts & OPT_NOKBC)
        rdcu_log("dos: hid: /NOKBC: nothing is written to the keyboard controller\n");
    if (RdcuClCbRegister(&HidRow) != RDCUCL_OK) {
        rdcu_log("dos: hid: the class was not registered\n");
        return;
    }
    h.registered = 1;
}

int rdcu_hid_registered(void)
{
    return h.registered != 0;
}

/* Each timer call, after the deferred run: the lock state at 40:17h, in the
   order of the keyboard's output report (num 1, caps 2, scroll 4), given to the
   core in its own order (scroll 1, num 2, caps 4) when it has changed; the core
   sends it from the worker, which it wakes. Then the queue moved on. */
void rdcu_hid_timer(void)
{
    u32 l, seq, bx, delay, rate;
    /* Record 0049, section 6: the DOS pointer block has its own producer. */
    if (!h.registered) {
        if (external_pointer) rdcu_kq_poll();
        return;
    }
    l = plat_kbd_leds();
    if (l != h.leds) {
        h.leds = l;
        h.led_sets++;
        HidSetLeds(((l & 4) ? ULED_SCROLL : 0) | ((l & 1) ? ULED_NUM : 0) | ((l & 2) ? ULED_CAPS : 0));
        /* DRAFT wording for the maintainers. */
        UsbLog(LOG_INFO, "dos: hid: lock state given to the core\n");
    }
    seq = rdcu_kq_typematic(&bx);
    if (seq != h.tm_seq) {
        /* a program set the typematic rate and delay (INT 16h AX=0305h, as MODE CON
           RATE= DELAY= does): given to the core, which keeps one setting for every
           keyboard, the rate from its next repeat and the delay from the next key
           pressed (record 0003, section 3.2). Until a program sets one the core's
           own 500 ms and 30 a second hold. */
        h.tm_seq = seq;
        if (rdcu_typematic(bx, &delay, &rate)) {
            HidSetTypematic(delay, rate);
            UsbLog(LOG_INFO, "dos: hid: typematic BX=%04x from INT 16h 0305h: delay %u ms, %u a second, given to the core\n",
                   bx, delay, rate);
        } else {
            UsbLog(LOG_INFO, "dos: hid: typematic BX=%04x from INT 16h 0305h out of range: not changed\n", bx);
        }
    }
    ring_timer();
    rdcu_kq_poll();
}

void rdcu_hid_figures(const char *when)
{
    UsbLog(LOG_INFO, "dos: figures %s: hid: %u keyboard(s), %u pointer(s); key events %u down, %u up; "
           "lock state given %u time(s); pointer events %u, absolute %u, the shell's mouse flags %04x, "
           "packets for the pointing device's handler %u\n",
           when, HidKeyboardCount(), HidMouseCount(), h.makes, h.breaks, h.led_sets, h.mouse, h.mouse_abs,
           rdcu_kq_flags(), rdcu_kqst.c2);
    UsbLog(LOG_INFO, "dos: figures %s: hid: bytes queued for the keyboard controller %u, most held %u, "
           "queue full %u; key events that waited for the %u ms gap %u, most at once %u, ring full %u\n",
           when, rdcu_kqst.bytes, rdcu_kqst.peak, rdcu_kqst.full, KEY_GAP_MS, h.waited, h.wait_max, h.overrun);
}
