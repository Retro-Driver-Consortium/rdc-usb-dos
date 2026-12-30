/* SPDX-License-Identifier: GPL-2.0-or-later */
/* rdculavh.c - RDCULAP.386, the built-in PS/2 pad in Windows 3.x 386 enhanced mode: who has
   the pad's port, the watch, and the way of a report (design record 0060). The state
   machine is written new; the packet queue, the call of the mouse driver, the look for
   other owners of the port and the signs of a lost pad are adapted from rdc-winhid's
   src/vxd/rdch386host.c (docs/legal-provenance.md).

   One rule above all: the PC's own keyboard types on. No byte of the keyboard is read here,
   no command byte is read or written, and every step that wrote to the controller ends with
   AEh, sent again at each tick until the controller has taken it. */
#include "ps2vxd.h"
#include "vxdhost.h"
#include "usb.h"
#include "hidid.h"
#include "platid.h"
#include "rdculav.h"

#define ST_OBF  0x01
#define ST_IBF  0x02
#define ST_PAD  0x21            /* a byte of the pad waits */

#define AUX_IRQ 12
#define SYS_DEVICE_INIT 1       /* the control messages, VMM.INC of the Windows 3.1 DDK */
#define SYS_INIT_COMPLETE 2
#define SYS_VM_TERMINATE 4
#define SYSTEM_EXIT 5
#define SYS_CRITICAL_EXIT 6
#define CREATE_VM 7
#define VM_NOT_EXECUTEABLE 0x0B

#ifndef LAP_LINEAR
#define LAP_LINEAR(vm, at) ((void *)(*(u32 *)((vm) + 4) + (at)))        /* CB_High_Linear */
#define LAP_CLIENT(vm) (*(struct crs **)((vm) + 8))                     /* CB_Client_Pointer */
#endif

#define PS2_STATUS_PAD 8
#define MX_RD 0x4452            /* the DOS driver's installation answer: BX, CX */
#define MX_LP 0x504C
#define MX_CU 0x5543            /* RDCUDOS.SYS's CX (rdcuapi.inc) */
#define CLIENT_CF 1UL

#define LOOK_MS 10              /* the timeout while the port is ours or changes hands, and until
                                   VKD's place in its packet is known */
#define REST_MS 50              /* and else */
#define GAP_MS 10               /* no byte to VKD for so long: between two of its packets */
#define GAP_LOOKS 200
#define UNREAD_MS 55            /* a byte of the pad that nobody has taken: ours */
#define FOREIGN_MS 500          /* and where VKD reads */
#define TRIP_MS 1000            /* the port stays off after a trip */
#define MINUTE_MS 60000UL
#define KEYS_MS 30              /* the event has not come: another machine has the critical section */
#define AGAIN_MS 1000
#define END_TRIES 50            /* a give-back at Windows' end or Disable, 10 ms apart */
#define PAD_CHECK_MS 1000
#define PAD_CHECK_BAD 12

struct wincb *cb;
static struct wincb options;
u32 plat_mode = PM_VXD;

/* The port (record 0060, section 2). In LAP_VKD the claim is off and every byte goes to
   Windows' keyboard driver; else our handler ends every IRQ 12. */
enum { LAP_VKD, LAP_OURS, LAP_BETWEEN, LAP_OFF };
static volatile int state;
static volatile int claimed;
static int usable;              /* section 4: the port may be asked for */
static int want;                /* a mouse driver has asked and got no answer yet */
static int shut;                /* the third trip: off until Windows ends */
static int terminating, exiting;
static u32 due;                 /* when the next step may be tried */
static unsigned looks;

static u32 system_vm, timer, event;
static u32 aux_handle;
static struct vid aux_share;
static int hook15, idle_installed;
static u16 usb_segment, usb_offset;     /* RDCUDOS.SYS's public block */

/* a step of ours at the controller */
static volatile int in_step;
static int no_window, skip_port, refused;
static u8 wrote, ae_owed, a7_owed, a8_owed;     /* owed: 1 to write, 2 written and not yet taken */
static int foreign;             /* WINUSB.386 was found late: the port is no business of ours */
static int for_pad;             /* D4h written, its data byte not yet */
static u32 last_window;

/* bytes of the pad */
static volatile u8 taken;       /* read by anyone: the watch's progress */
static volatile u32 passed;     /* gone to VKD */
static volatile u8 vkd3;        /* how far VKD is in its packet of three, */
static int vkd3_known;          /* from the first pause after our share of IRQ 12 on */
static u32 gap_seen, gap_at;
static u8 watch_seen;
static int watch_on;
static u32 watch_at, trip1, trip2;
static int trips;

static u32 check_ms, check_good, check_bad;
static int checked, resumed;

/* ---- the controller ---- */

void lap_outb(u16 port, u8 v)
{
    wrote = 1;
    for_pad = port == 0x64 && v == 0xD4;
    outb(port, v);
}

u8 lap_inb(u16 port)
{
    if (port == 0x60) ++taken;
    return inb(port);
}

static int ibf_free(u32 us)
{
    while (inb(0x64) & ST_IBF) {
        if (us < 20) return 0;
        lap_stall(20);
        us -= 20;
    }
    return 1;
}

/* One pass at an owed command, as the DOS driver's kb_step: written where the input buffer
   is free, done with once the controller has taken it. */
static void pay(u8 *owed, u8 command)
{
    if (!*owed || (inb(0x64) & ST_IBF)) return;
    if (*owed == 1) {
        outb(0x64, command);
        *owed = 2;
        if (!ibf_free(2000)) return;
    }
    *owed = 0;
}

static void keyboard_on(void)
{
    wrote = 0;
    ae_owed = 1;
    (void)ibf_free(20000);
    pay(&ae_owed, 0xAE);
}

static void port_off(void)
{
    a7_owed = 1;
    pay(&a7_owed, 0xA7);
}

/* The pending interrupts but the keyboard's, whose handler may write a byte of its own to
   port 60h or read a byte of the pad there. The PIC's other bits are left to whoever
   changes them meanwhile. */
static void let_in_but_keys(void)
{
    u8 found = inb(0x21) & 2;

    if (!found) outb(0x21, inb(0x21) | 2);
    lap_let_in();
    if (!found) outb(0x21, inb(0x21) & ~2);
}

/* The pending interrupts, let in from inside a step: the keyboard on first, and not with a
   byte of the pad waiting, which VKD's IRQ 1 handler would take for a key. While the pad is
   let go (no_window) only a controller that stands still opens one: it has passed no F4h on. */
static int pads(u8 st)
{
    return (st & ST_PAD) == ST_PAD;
}

static int pad_waits(void)
{
    return pads(inb(0x64));
}

static void window(int open_first)
{
    u8 st;

    if (no_window && open_first) return;
    if (open_first && wrote) {
        if (pad_waits()) return;
        keyboard_on();
    }
    /* The keyboard's interrupt comes in only with a byte of its own waiting, which keeps the
       pad's out until it is read: with the buffer empty one of the pad's could come between
       the look above and the interrupt, and would be read as a key. */
    st = inb(0x64);                     /* one look for both */
    if (pads(st)) return;
    if (for_pad || !(st & ST_OBF)) let_in_but_keys();
    else lap_let_in();
    last_window = lap_clock();
}

/* The waits of the device code. A window comes out of a wait for an answer of the pad's
   (50 us and more). It comes too out of one for a controller that stands still (2 us at a
   time), then without an AEh: the caller's next byte may be a command's data, which an AEh
   between would send to the keyboard. After D4h that is so only when the controller has stood
   still for 20 ms, and the keyboard's interrupt waits even then: its handler could write a
   byte that takes the place of D4h's data. */
void plat_udelay(u32 us)
{
    u32 since;

    lap_stall(us);
    if (!in_step || (since = lap_clock() - last_window) < LAP_CLOCKS_MS) return;
    if (us < 50) {
        if (!(inb(0x64) & ST_IBF) || (for_pad && since < 20 * LAP_CLOCKS_MS)) return;
    }
    window(us >= 50);
}

u32 plat_ms(void)
{
    return vmm_system_time();
}

void plat_putc(char c)
{
    (void)c;
}

static u32 step_begin(void)
{
    u32 flags = irq_save();

    in_step = 1;
    refused = no_window = 0;
    last_window = lap_clock();
    return flags;
}

static void step_end(u32 flags)
{
    if (wrote) keyboard_on();
    if (claimed && state == LAP_OFF) port_off();
    in_step = 0;
    irq_restore(flags);
}

/* In the place of kbc_begin: refused, with nothing sent to the pad, where a key waits or
   comes, or the controller is busy. The caller asks again later. */
extern int kbc_begin(u8 *ccb);
int lap_kbc_begin(u8 *ccb)
{
    u8 st = inb(0x64);

    if (skip_port) return -1;
    if ((st & ST_IBF) || (st & ST_PAD) == ST_OBF || kbc_begin(ccb)) {
        refused = 1;
        return -1;
    }
    return 0;
}

/* A test build (build-builtin-386.py --steps) puts code here that tells what a step came
   to and how long it took. The driver itself has none. */
#ifdef LAP_STEPS
#include "lapsteps.h"
#else
#define STEP_START
#define STEP_CAME_TO(what, result) ((void)0)
#endif

/* ---- the queue to the mouse driver ---- */

struct pointer_packet {
    int dx, dy, dz, dw;
    unsigned buttons, pad, absolute, message;   /* pad: those of them that are the pad's */
    unsigned from_pad;
};
static struct pointer_packet packets[32];
static unsigned head, tail;
static unsigned held;           /* the buttons the pad holds now, */
static unsigned held_i2c;       /* and the I2C devices */
static int i2c_started;
volatile unsigned lap_hwint_depth;      /* in our share of IRQ 12: no call of PLAT.386's */
static u16 client_seg, client_off;
static u32 route_vm;            /* the machine the last report went to */
static unsigned told;           /* the buttons the mouse driver was told */
static int dispatching;
static u32 served;              /* when the event last read the I2C devices */

static void queue_event(void)
{
    if (!exiting && !terminating && !event && !dispatching)
        event = lap_queue_event(system_vm);
}

/* Interrupts off. */
static void offer(int dx, int dy, int dz, int dw, unsigned absolute, unsigned message, int from_pad)
{
    struct pointer_packet *p = 0;
    unsigned next = (head + 1) % ARRAY_SIZE(packets), all = held | held_i2c;

    if (exiting || terminating) return;
    if (head != tail) p = &packets[(head + ARRAY_SIZE(packets) - 1) % ARRAY_SIZE(packets)];
    if (p && !p->message && !message && !absolute && !p->absolute && p->buttons == all &&
        p->pad == held && p->from_pad == (unsigned)from_pad) {
        p->dx += dx;
        p->dy += dy;
        p->dz += dz;
        p->dw += dw;
    } else {
        if (next == tail) next = head;      /* full: the newest takes the last place */
        else {
            p = &packets[head];
            head = next;
        }
        p->dx = dx;
        p->dy = dy;
        p->dz = dz;
        p->dw = dw;
        p->absolute = absolute;
        p->message = message;
        p->buttons = all;
        p->pad = held;
        p->from_pad = from_pad;
    }
    queue_event();
}

static void report(int dx, int dy, int dz, int dw, int buttons, unsigned absolute)
{
    u32 flags = irq_save();

    if (state == LAP_OURS) {
        held = (unsigned)buttons & 0x1F;
        offer(dx, dy, dz, dw, absolute, 0, 1);
    }
    irq_restore(flags);
}

void vxd_ps2_mouse(int dx, int dy, int dz, int dw, int buttons)
{
    report(dx, dy, dz, dw, buttons, 0);
}

void vxd_ps2_mouse_abs(int x, int y, int dz, int dw, int buttons)
{
    report((u16)x, (u16)y, dz, dw, buttons, 1);
}

void plat_mouse(int dx, int dy, int dz, int dw, int buttons)
{
    report(dx, dy, dz, dw, buttons, 0);
}

static void report_i2c(int dx, int dy, int dz, int dw, int buttons, unsigned absolute)
{
    u32 flags = irq_save();

    held_i2c = (unsigned)buttons & 0x1F;
    offer(dx, dy, dz, dw, absolute, 0, 0);
    irq_restore(flags);
}

void lap_i2c_mouse(int dx, int dy, int dz, int dw, int buttons)
{
    report_i2c(dx, dy, dz, dw, buttons, 0);
}

void lap_i2c_mouse_abs(int x, int y, int dz, int dw, int buttons)
{
    report_i2c((u16)x, (u16)y, dz, dw, buttons, 1);
}

static void tell(unsigned message)
{
    u32 flags = irq_save();

    held = 0;
    offer(0, 0, 0, 0, 0, message, 0);
    if (held_i2c) offer(0, 0, 0, 0, 0, 0, 0);   /* the mouse driver has let every button go */
    irq_restore(flags);
}

/* ---- what the device code asks of its host ---- */

void vxd_input_init(void) { }

u32 __cdecl lap_irq_acquire(struct vid *descriptor)
{
    (void)descriptor;
    return aux_handle;          /* taken at Init_Complete and kept */
}

void __cdecl lap_irq_keep(u32 handle)
{
    (void)handle;
}

u32 __cdecl lap_hook_kept(u32 number, void *handler)
{
    (void)number;
    (void)handler;
    return 0;
}

u32 __cdecl vmm_unhook_v86_int(u32 number, void *handler)
{
    (void)number;
    (void)handler;
    return (u32)-1;
}

int smbtp_start(int kind, u8 addr, void (*out)(int, int, int, int, int))
{
    (void)kind;
    (void)addr;
    (void)out;
    return -1;                  /* record 0060: the SMBus side is slice S7's */
}

void smbtp_stop(void) { }
int smbtp_active(void) { return 0; }
int smbtp_reached(void) { return 0; }

/* ---- IRQ 12, called before VKD's handler: 1 passes it on ---- */

u32 lap_hwint(u32 handle)
{
    int waits;

    if (handle != aux_handle || !aux_handle) return 1;
    waits = (inb(0x64) & ST_PAD) == ST_PAD;
    if (foreign && waits) return 1;
    if (!claimed) {
        if (waits) {            /* VKD reads the one byte */
            ++taken;
            ++passed;
            vkd3 = (u8)(vkd3 == 2 ? 0 : vkd3 + 1);
            return 1;
        }
    } else if (waits && !in_step) {
        ++taken;
        if (state != LAP_OURS) (void)inb(0x60);
        else {
            int passes;

            ++lap_hwint_depth;
            passes = ps2_hwint(handle);
            --lap_hwint_depth;
            if (!passes) return 0;              /* it has ended the interrupt */
        }
    }
    /* No byte of the pad, or one a step of ours reads: nobody below may read port 60h now. */
    vpicd_phys_eoi(handle);
    return 0;
}

/* ---- the steps ---- */

enum { DONE, NOT_BEGUN, FAILED };

/* The pad set up in its own protocol (record 0060, section 5). */
static int take(void)
{
    u32 flags = step_begin();
    u8 before = taken;
    int from = state, result;
    STEP_START

    claimed = 1;
    state = LAP_BETWEEN;
    if (!ps2_start(AUX_IRQ)) {
        if (ps2_status() & PS2_STATUS_PAD) {
            state = LAP_OURS;
            result = DONE;
        } else {                /* another device answers there now */
            skip_port = 1;
            ps2_stop();
            skip_port = 0;
            result = FAILED;
        }
    } else result = refused ? NOT_BEGUN : FAILED;
    if (result == NOT_BEGUN && from == LAP_VKD && before == taken && (inb(0x64) & ST_PAD) != ST_PAD) {
        claimed = 0;            /* VKD has missed nothing */
        state = LAP_VKD;
    } else if (result == FAILED || (result == NOT_BEGUN && from == LAP_VKD)) state = LAP_OFF;
    checked = resumed = 0;
    step_end(flags);
    STEP_CAME_TO("take", result);
    return result;
}

/* One answer of the pad let through to VKD, which is inside a packet. */
static int pass_one(void)
{
    u32 before = passed;
    unsigned n;

    if (kbc_write(0xD4, 0xE6)) return 0;
    claimed = 0;
    for (n = 0; n < 600 && passed == before; ++n) {
        lap_stall(50);
        let_in_but_keys();
    }
    claimed = 1;
    return passed != before;
}

/* The keyboard held off and no byte of it on the way: a key in the output buffer would keep
   the pad's answer out while interrupts are off. The step's end turns it on again. */
static int keys_held(void)
{
    unsigned tries, us;

    for (tries = 0; tries < 20; ++tries) {
        if (kbc_cmd(0xAD) || !ibf_free(20000)) return 0;
        for (us = 0; us < 2000 && !(inb(0x64) & ST_OBF); us += 50) lap_stall(50);
        if (us >= 2000) return 1;
        if ((inb(0x64) & ST_PAD) == ST_PAD) (void)lap_inb(0x60);
        window(1);
    }
    return 0;
}

/* The pad a plain mouse as VKD set it up, and its port VKD's (section 6). */
static int give_back(void)
{
    static const u8 set_up[] = { 0xE6, 0xE8, 3, 0xF3, 40 };
    u32 flags = step_begin();
    int result = NOT_BEGUN;
    unsigned i;
    u8 ccb;
    STEP_START

    if (!lap_kbc_begin(&ccb)) {
        result = FAILED;
        aux_cmd(0xF5);
        if (aux_cmd(0xFF) || aux_read(1000) != 0xAA || aux_read(30) != 0) goto close;
        for (i = 0; i < sizeof(set_up); ++i)
            if (aux_cmd(set_up[i])) goto close;
        while (vkd3) if (!keys_held() || !pass_one()) goto close;
        if (!keys_held()) goto close;
        no_window = 1;          /* the claim ends as F4h is answered */
        if (!aux_cmd(0xF4)) {
            result = DONE;
            claimed = 0;
            state = LAP_VKD;
        }
close:  kbc_end(ccb, 1);
    }
    step_end(flags);
    STEP_CAME_TO("back", result);
    return result;
}

/* Out of X, whatever comes next: the decoding ends, the buttons are let go. */
static void leave(int next)
{
    u32 flags = irq_save();

    skip_port = 1;
    ps2_stop();
    skip_port = 0;
    claimed = 1;
    state = next;
    held = 0;
    offer(0, 0, 0, 0, 0, 0, 1);
    irq_restore(flags);
    due = plat_ms();
}

/* The port is VKD's, or on the way there: at Disable and at Windows' end. */
static void give_back_now(void)
{
    unsigned n;
    int result = NOT_BEGUN;

    if (state == LAP_OURS || state == LAP_BETWEEN) leave(LAP_OFF);
    for (n = 0; state == LAP_OFF && !shut && n < END_TRIES && result != FAILED; ++n) {
        result = give_back();
        if (result == NOT_BEGUN) {
            u32 flags = step_begin();
            plat_udelay(10000);
            step_end(flags);
        }
    }
    due = plat_ms() + AGAIN_MS;
}

/* ---- the watch (section 8) ---- */

static void trip(u32 now)
{
    int vkd = !claimed;
    STEP_START

    port_off();
    if ((inb(0x64) & ST_PAD) == ST_PAD) {
        (void)inb(0x60);
        ++taken;
    }
    if (trips >= 2 && now - trip2 < MINUTE_MS) shut = 1;
    trip2 = trip1;
    trip1 = now;
    ++trips;
    leave(shut || vkd ? LAP_OFF : LAP_BETWEEN);
    if (vkd || shut) tell(LAP_MSG_LOST);
    due = now + TRIP_MS;
    STEP_CAME_TO("trip", trips);
}

static void watch(u32 now)
{
    u32 flags = irq_save();

    if ((inb(0x64) & ST_PAD) != ST_PAD) watch_on = 0;
    else if (!watch_on || watch_seen != taken) {
        watch_on = 1;
        watch_seen = taken;
        watch_at = now;
    } else if (now - watch_at >= (claimed ? UNREAD_MS : FOREIGN_MS)) {
        watch_on = 0;
        trip(now);
    }
    irq_restore(flags);
}

/* A pad that fell back to its power-on protocol, reset itself, or went through a resume. */
static int pad_lost(u32 now)
{
    u32 good, bad;
    int lost = 0;

    if (resumed || ps2_relative_restart_due()) return 1;
    if (checked && now - check_ms <= PAD_CHECK_MS) return 0;
    good = ps2tp_stats(&bad);
    if (checked) lost = good == check_good && bad - check_bad >= PAD_CHECK_BAD;
    checked = 1;
    check_ms = now;
    check_good = good;
    check_bad = bad;
    return lost;
}

/* Between two packets of VKD's: nothing waits and nothing has gone to it for a look. */
static int gap(u32 now)
{
    if (passed != gap_seen || (inb(0x64) & ST_OBF)) {
        gap_seen = passed;
        gap_at = now;
        return 0;
    }
    return now - gap_at >= GAP_MS;
}

static int is_due(u32 now)
{
    return (s32)(now - due) >= 0;
}

static void answered(int taken_now)
{
    want = 0;
    tell(taken_now ? LAP_MSG_READY : LAP_MSG_LOST);
}

static void machine(void)
{
    u32 now = plat_ms(), flags;
    int result;

    if (in_step || exiting) return;
    flags = irq_save();         /* the DOS driver's debt too, where the port is not taken */
    pay(&ae_owed, 0xAE);
    pay(&a7_owed, 0xA7);
    pay(&a8_owed, 0xA8);
    irq_restore(flags);
    if (!usable) return;
    watch(now);

    switch (state) {
    case LAP_VKD:
        flags = irq_save();
        result = NOT_BEGUN;
        if (gap(now)) {
            if (!vkd3_known) vkd3 = 0;
            vkd3_known = 1;
            if (want && is_due(now) && !(ae_owed | a7_owed)) {
                result = take();
                if (result == NOT_BEGUN) due = now + LOOK_MS;
            }
        }
        if (state == LAP_OFF) {         /* no packet of VKD's comes to let a button go */
            held = 0;
            offer(0, 0, 0, 0, 0, 0, 1);
        }
        irq_restore(flags);
        if (!want) break;
        if (result == DONE) answered(1);
        else if (result == FAILED || !looks || !--looks) answered(0);
        break;
    case LAP_OURS:
        if (pad_lost(now)) leave(LAP_BETWEEN);
        ps2tp_tick();
        break;
    case LAP_BETWEEN:
        if (!is_due(now)) break;
        result = take();
        due = plat_ms() + LOOK_MS;
        if (result == DONE) tell(LAP_MSG_READY);
        else if (result == FAILED) tell(LAP_MSG_LOST);
        break;
    case LAP_OFF:
        if (shut || !is_due(now)) break;
        result = give_back();
        due = plat_ms() + (result == NOT_BEGUN ? LOOK_MS : AGAIN_MS);
        break;
    }
}

/* ---- wake-ups ---- */

static int i2c_works(void)
{
    return lap_i2c_serving() || lap_i2c_stop_pending() || lap_keys_wait();
}

static void arm(void)
{
    if (!timer && !exiting && (usable || ae_owed || a8_owed || i2c_works()))
        timer = vmm_set_timeout(i2c_works() || state != LAP_VKD || want || !vkd3_known || head != tail ? LOOK_MS : REST_MS,
                                (void *)lap_timer_thunk, 0);
}

static void arm_now(void)
{
    u32 flags = irq_save(), old = timer;

    timer = 0;
    arm();
    if (timer) {
        if (old) vmm_cancel_timeout(old);
    } else timer = old;         /* no other to be had: the one there is stays */
    irq_restore(flags);
}

void lap_dos_wake(void)
{
    arm();
}

/* No timeout to watch the port with. */
static void unwatched(void)
{
    if (state != LAP_OURS && state != LAP_BETWEEN) return;
    give_back_now();
    tell(LAP_MSG_LOST);         /* or the mouse driver would leave out Windows' next packets */
}

void __cdecl lap_timer(void)
{
    timer = 0;
    arm();                      /* first: the watch does not depend on what comes */
    machine();
    if (state == LAP_OURS || i2c_started) ptp_tick();
    if (!timer) arm();
    if (!timer) unwatched();
    (void)lap_dos_waits();
    if (lap_keys_wanted() && i2c_works() && !exiting && !terminating && plat_ms() - served >= KEYS_MS &&
        (event || dispatching || lap_keys_held())) {
        /* lap_event was asked for and does not come until a key is there: VKD waits for one
           inside our call, or a machine does that has the critical section. From here a key
           comes as it would from the PS/2 keyboard's interrupt, in whichever machine runs. */
        lap_i2c_read();
        lap_keys_send();
    }
    /* reports that wait, or a machine that has lost the mouse and may hold a button */
    if (head != tail || (route_vm && vmd_mouse_owner() != route_vm) || i2c_works()) queue_event();
}

/* The System VM idle: another try where VMM gave no timeout, and without one the look
   itself, so that a debt is paid and a byte that waits is seen. */
void __cdecl lap_idle(u32 vm)
{
    if (vm != system_vm || timer) return;
    arm();
    if (timer || exiting) return;
    (void)lap_dos_waits();
    if (head != tail || i2c_works()) queue_event();
    machine();
    unwatched();
}

/* Power_Event of the Windows 3.1 VMM, the notices of WM_POWER. */
void __cdecl lap_power(u32 notice)
{
    if (notice == 2 || notice == 3) {
        resumed = 1;
        lap_i2c_again();
    }
}

/* ---- delivery, in an event of the System VM ---- */

static void call_mouse(struct crs *client, const struct pointer_packet *p)
{
    struct crs saved;

    vmm_save_client(&saved, client);
    lap_begin_pm(client);
    client->eax = (u16)p->dx;
    client->ebx = p->message ? state == LAP_OURS : (u16)p->dy;
    client->ecx = p->message ? 0 : p->buttons | p->pad << 8;
    client->edx = (u16)p->dz;
    client->esi = (u16)p->dw;
    client->edi = p->message ? p->message : p->absolute | (p->from_pad ? LAP_FROM_PAD : 0);
    lap_call_far(client_seg, client_off, client);
    vmm_restore_client(&saved, client);
    told = p->message ? 0 : p->buttons;
}

/* The machine that loses the mouse must not keep a button. */
static void follow_mouse(struct crs *client)
{
    struct pointer_packet released;
    u32 target = vmd_mouse_owner();

    if (target == route_vm) return;
    if (route_vm && route_vm != system_vm) lap_dos_post(route_vm, 0, 0, 0, 0);
    route_vm = target;
    if (target != system_vm && told && client_seg) {
        memset(&released, 0, sizeof(released));
        released.from_pad = state == LAP_OURS;
        call_mouse(client, &released);
    }
}

void __cdecl lap_event(u32 vm, struct crs *client)
{
    struct pointer_packet p;
    unsigned n;
    u32 flags;

    event = 0;
    /* nor inside VKD's call in the timeout */
    if (vm != system_vm || exiting || terminating || dispatching || lap_keys_held()) return;
    dispatching = 1;
    served = plat_ms();
    lap_i2c_poll();             /* what it reports goes with the rest below */
    lap_keys_send();
    lap_keys_lights();
    if (!lap_i2c_serving() && held_i2c) report_i2c(0, 0, 0, 0, 0, 0);
    follow_mouse(client);
    for (n = 0; n < ARRAY_SIZE(packets); ++n) {
        flags = irq_save();
        if (head == tail) {
            irq_restore(flags);
            break;
        }
        p = packets[tail];
        tail = (tail + 1) % ARRAY_SIZE(packets);
        irq_restore(flags);
        if (!p.message && route_vm != system_vm) {
            if (p.absolute) p.dx = p.dy = 0;
            lap_dos_post(route_vm, p.dx, p.dy, p.dz, p.buttons);
        } else if (client_seg) call_mouse(client, &p);
        else told = 0;
        if (exiting || terminating) break;
    }
    dispatching = 0;
    if (head != tail) queue_event();
}

/* ---- the start ---- */

/* The segment of a DOS driver by its installation answer; the answer's ES:DI too. */
static u16 resident(struct crs *client, u16 name, u16 *offset)
{
    struct crs saved;
    u16 segment = 0;
    unsigned id;

    vmm_save_client(&saved, client);
    for (id = PLAT_MX_FIRST; id <= PLAT_MX_LAST; ++id) {
        lap_begin_v86(client);
        client->eax = id << 8;
        client->ebx = client->ecx = client->edx = client->edi = client->es = 0;
        lap_exec_int(0x2F, client);
        if ((u8)client->eax == 0xFF && (u16)client->ebx == MX_RD && (u16)client->ecx == name) {
            segment = client->es;
            *offset = (u16)client->edi;
            break;
        }
    }
    vmm_restore_client(&saved, client);
    return segment;
}

/* The entry of another VxD, 0: none (INT 2Fh 1684h): the V86 one, or, in a protected mode
   program's call, that for such programs. RDCUENH.386 and WINUSB.386 have the second alone. */
static u32 vxd_entry(struct crs *client, u16 device_id, int pm)
{
    struct crs saved;
    u32 entry;

    vmm_save_client(&saved, client);
    if (pm) lap_begin_pm(client);
    else lap_begin_v86(client);
    client->eax = 0x1684;
    client->ebx = device_id;
    client->es = 0;
    client->edi = 0;
    lap_exec_int(0x2F, client);
    entry = (u32)client->es << 16 | (u16)client->edi;
    vmm_restore_client(&saved, client);
    return entry;
}

/* PLAT.386 with input of its own; one that carries the bus alone is no owner. CAPS and
   VERSION are its answer, 0: none. */
static int platform_input(struct crs *client, u32 *version, u32 *caps)
{
    struct crs saved;
    u32 entry = vxd_entry(client, PLAT_VXD_ID, 0);
    int readable;

    if (!entry) return 0;
    vmm_save_client(&saved, client);
    lap_begin_v86(client);
    client->eax = PLAT_API_GET_BUS_TABLE;
    lap_call_far(entry >> 16, (u16)entry, client);
    readable = (u16)client->eax == 0 && client->ecx == PLAT_QUERY_SIG;
    vmm_restore_client(&saved, client);
    if (!readable) return 1;
    *version = (u16)plat_get_version(caps);
    return *version < HID_PLAT_CAP_MIN_VERSION || !(*caps & PLAT_CAP_VALID) || (*caps & PLAT_CAP_INPUT);
}

/* VKD answers C206h where it set a pointing device up, and holds IRQ 12 then. */
static int vkd_serves(struct crs *client)
{
    struct crs saved;
    int served;

    if (!lap_irq_busy(AUX_IRQ)) return 0;
    vmm_save_client(&saved, client);
    lap_begin_v86(client);
    client->eax = 0xC206;
    client->ebx = 0;
    client->eflags |= CLIENT_CF;
    lap_exec_int(0x15, client);
    served = !(client->eflags & CLIENT_CF);
    vmm_restore_client(&saved, client);
    return served;
}

static void init_complete(void)
{
    struct crs *client = LAP_CLIENT(system_vm);
    const u8 *dos, *note;
    u16 segment, offset = 0;
    u32 flags, version = 0, caps = 0;
    int foreign;
    STEP_START

    STEP_CAME_TO("init", (client != 0) | hook15 << 1 | idle_installed << 2);

    if (!client || !hook15 || !idle_installed || !lap_clock_init()) return;
    segment = resident(client, MX_LP, &offset);
    STEP_CAME_TO("resident", segment);
    if (!segment) return;
    dos = (const u8 *)LAP_LINEAR(system_vm, (u32)segment << 4);
    note = dos + offset + LAP_NOTE;
    if (*(const u32 *)note != LAP_NOTE_MARK) return;
    /* an AEh the DOS driver still owed as Windows took the ports */
    ae_owed = dos[*(const u16 *)(note + 4)] != 0;
    arm();
    usb_segment = resident(client, MX_CU, &usb_offset);
    foreign = platform_input(client, &version, &caps);
    lap_keys_start((*(const u32 *)(dos + offset + LAP_FLAGS) & LAP_I2CKBD) != 0);
    if (!(*(const u32 *)(dos + offset + LAP_OPTIONS) & LAP_NOI2C)) i2c_started = lap_i2c_start(system_vm, version, caps);
    STEP_CAME_TO("i2c", i2c_started);
    served = plat_ms();
    if (i2c_started) arm();
    if (foreign || !(*(const u32 *)(dos + offset + LAP_FLAGS) & LAP_PAD) || vxd_entry(client, WINUSB_VXD_ID, 0) || !vkd_serves(client)) return;
    STEP_CAME_TO("admitted", 1);
    flags = irq_save();
    aux_share.irq = AUX_IRQ;
    aux_share.options = 2;      /* VPICD_Opt_Can_Share: the last to come is called first */
    aux_share.hw_int = (u32)thk_hwint;
    aux_share.iret_timeout = 500;
    aux_handle = vpicd_virtualize(&aux_share);
    irq_restore(flags);
    if (!aux_handle) return;
    ps2tp_noscroll = (*(const u32 *)(dos + offset + LAP_FLAGS) & LAP_NOSTICK) != 0;
    options.opts2 = *(const u16 *)(dos + offset + LAP_OPTS2);
    /* in memory: OR CH, 20h would read as INT 20h, a VxD's service call, to check-imports.py */
    ((u8 *)&options.opts2)[1] |= OPT2_NOSMB >> 8;
    kbc_no_capture = 1;
    kbc_host_ccb = 0x47;        /* stands for a command byte; its aux interrupt bit is VKD's setting */
    gap_at = plat_ms();
    usable = 1;
    arm_now();
}

/* Windows ends, or its System VM does. */
static void finish(void)
{
    client_seg = client_off = 0;
    want = 0;
    head = tail = 0;
    if (usable && state != LAP_VKD) {
        shut = 0;
        give_back_now();
        if (state == LAP_OFF) shut = 1;
    }
}

unsigned __cdecl lap_control(u32 message, u32 vm)
{
    u32 flags;

    switch (message) {
    case SYS_DEVICE_INIT:
        cb = &options;
        system_vm = vmm_sys_vm();
        hook15 = lap_dos_init() && !vmm_hook_v86_int(0x15, (void *)thk_int15);
        if (hook15) lap_dos_create(system_vm);
        idle_installed = lap_install_idle();
        break;                  /* never an error: that could stop Windows' start */
    case SYS_INIT_COMPLETE:
        init_complete();
        break;
    case SYS_VM_TERMINATE:
        if (vm != system_vm) break;
        lap_i2c_close();
        lap_i2c_poll();
        lap_keys_leave(system_vm);
        terminating = 1;
        finish();
        break;
    case CREATE_VM:
        lap_dos_create(vm);
        break;
    case VM_NOT_EXECUTEABLE:
        lap_dos_end(vm);
        lap_keys_ended(vm);
        if (route_vm == vm) route_vm = 0;
        break;
    case SYSTEM_EXIT:
        lap_i2c_exit();
        lap_keys_leave(system_vm);
        terminating = 1;
        finish();
        exiting = 1;
        if (timer) vmm_cancel_timeout(timer);
        if (event) vmm_cancel_priority_event(event, system_vm);
        timer = event = 0;
        break;
    case SYS_CRITICAL_EXIT:
        exiting = 1;
        flags = irq_save();
        if (usable) {           /* nobody reads the pad from here until DOS has it again */
            port_off();
            keyboard_on();
            pay(&a7_owed, 0xA7);
            pay(&ae_owed, 0xAE);
        }
        irq_restore(flags);
        break;
    }
    return 0;
}

/* INT 15h of every virtual machine, before VKD answers it: C2h is noted and goes on. */
u32 __cdecl lap_int15(u32 vm, struct crs *client)
{
    if (vm != system_vm) lap_dos_bios_call(vm, client);
    return 1;
}

/* ---- the entry for the mouse driver (section 9) ---- */

void __cdecl lap_pm(u32 vm, struct crs *client)
{
    unsigned function = (u16)client->eax;
    u32 flags;

    client->eax |= 0xFFFF;
    if (vm != system_vm) return;
    switch (function) {
    case 0:
        client->eax = (client->eax & 0xFFFF0000UL) | LAP_VERSION;
        client->ebx = (client->ebx & 0xFFFF0000UL) | LAP_ABI;
        client->eflags &= ~CLIENT_CF;
        break;
    case 1:
        if ((!usable && !lap_i2c_serving()) || terminating || exiting || !(u16)client->ecx ||
            (u16)client->ebx != HID_PM_MOUSE_ASYNC) break;
        if (vxd_entry(client, WINUSB_VXD_ID, 1)) {      /* it drives the port itself */
            if (state != LAP_OURS && state != LAP_BETWEEN && !in_step) {
                foreign = 1;
                usable = 0;
                a7_owed = 0;
                a8_owed = claimed != 0; /* the watch had turned the port off */
                claimed = shut = 0;
                state = LAP_VKD;
                arm();
            }
            break;
        }
        if (shut && !lap_i2c_serving()) break;
        lap_dos_find_int33(vxd_entry(client, LAP_ENH_ID, 1) ? usb_segment : 0, usb_offset);
        flags = irq_save();
        client_seg = (u16)client->ecx;
        client_off = (u16)client->edx;
        head = tail = 0;
        told = 0;
        looks = GAP_LOOKS;
        due = plat_ms();
        want = usable && !shut && state != LAP_OURS && state != LAP_BETWEEN;
        if (state == LAP_OURS) tell(LAP_MSG_READY);
        irq_restore(flags);
        arm_now();
        client->eax = (client->eax & 0xFFFF0000UL) | (usable && !shut);
        break;
    case 2:
        flags = irq_save();
        client_seg = client_off = 0;
        want = 0;
        head = tail = 0;
        irq_restore(flags);
        if (route_vm && route_vm != system_vm) lap_dos_post(route_vm, 0, 0, 0, 0);
        if (usable && !in_step) give_back_now();
        client->eax &= 0xFFFF0000UL;
        break;
    }
}
