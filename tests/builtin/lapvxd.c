/* SPDX-License-Identifier: GPL-2.0-or-later */
/* lapvxd.c - RDCULAP.386's host (src/builtin/vxd/rdculavh.c, rdculavd.c, rdculavt.c) with
   rdc-winhid's controller layer and pad code as they are linked into it, on a model of the
   8042, the two interrupts, the timer chip, the PC's keyboard, a Synaptics pad, Windows' own
   keyboard driver and the services of VMM (design record 0060, section 13). lapvxd.py builds
   and sweeps it. Test code, not a driver of this project; written new in rdc-usb-dos.

   Time is counted in microseconds and passes by port accesses, a microsecond each, and in
   the idle loop. An interrupt is delivered where the processor's interrupt flag is set. */
#include <stdio.h>
#include <stdlib.h>
#include "ps2vxd.h"
#include "vxdhost.h"
#include "usb.h"
#include "rdculav.h"

/* core.h declares some of string.h its own way */
extern int strcmp(const char *, const char *);
extern char *strchr(const char *, int);
extern void *memmove(void *, const void *, unsigned);

#define MS 1000UL
typedef unsigned long long clk;

unsigned __cdecl lap_control(u32 message, u32 vm);
void __cdecl lap_timer(void);
void __cdecl lap_event(u32 vm, struct crs *client);
void __cdecl lap_idle(u32 vm);
void __cdecl lap_power(u32 notice);
u32 __cdecl lap_int15(u32 vm, struct crs *client);
void __cdecl lap_pm(u32 vm, struct crs *client);
u32 lap_hwint(u32 handle);

static clk now, off_since, off_most;
static clk stood_from, stood_off;       /* the controller stands still with a byte of the pad in it */
static int iflag = 1, in_interrupt;
static const char *failure;
static int verbose, quiet_end;
static unsigned long accesses, fault_at, fault_from;  /* fault_from: count from that ADh on */
static unsigned begun, shift, owed;     /* owed: Windows starts with an AEh the DOS driver owes */
static const char *fault = "";

static void bad(const char *text)
{
    if (!failure) failure = text;
    if (verbose) printf("%8llu us: %s\n", now, text);
}

/* ---- the PC's keyboard and the controller ---- */
static struct { u8 byte; clk at; } keyq[64];
static int keyn;
static u8 wire;                 /* a key byte on its way */
static clk wire_at, next_key;
static int typing, on_wire;
static u8 code;
#define KEYS 32768
static u8 sent[KEYS], got[KEYS];
static clk sent_at[KEYS], slowest, excuse, key_most = 300 * MS;   /* once the controller runs again */
static int nsent, ngot;

static int obf, obf_aux, ibf, ibf_port, pending = -1;
static u8 obf_byte, ibf_byte;
static clk ibf_at, stuck_until, unread;
static int kdis, adis;
static int irr1, irr12, mask12, mask1;

/* ---- the pad ---- */
static u8 padq[64];
static clk padq_at[64];
static int padn;
static int native, streaming, pad_cmd = -1, args, arg[4], moving;
static int pad_mode;            /* 0 ok, 1 silent, 2 ignores its reset, 3 late, 4 acknowledges it alone, 5 one answer late */
static clk late_at;
static int no_ack, late;
static clk next_byte, pad_busy;
static int packet_pos, commands, resets;
static u8 pad_buttons;
static clk last_pad_byte;
static int pause_at;            /* the pad stands still for a while behind this byte of a packet */

static void pad_say(u8 b, clk after)
{
    if (no_ack && b == 0xFA) {
        no_ack = 0;
        return;
    }
    if (padn == 64) return;
    padq[padn] = b;
    padq_at[padn++] = now + after;
}

static void pad_byte_in(u8 v)
{
    clk ack = pad_mode == 3 ? 40 * MS : 300;

    ++commands;
    if (pad_mode == 1) return;
    if (pad_mode == 5) {                /* this command's answer comes behind later ones */
        pad_mode = 0;
        no_ack = 1;
        late_at = now + 60 * MS;
    }
    if (v == 0xFF && pad_mode == 2) return;
    if (v == 0xFF && pad_mode == 4 && pad_cmd < 0) {
        padn = 0;
        pad_say(0xFA, ack);
        return;
    }
    padn = packet_pos = 0;      /* a command cuts a report short */
    last_pad_byte = now;
    if (pad_cmd >= 0) {
        int c = pad_cmd;
        pad_cmd = -1;
        pad_say(0xFA, ack);
        if (c == 0xE8) {
            arg[args & 3] = v & 3;
            ++args;
        } else if (c == 0xF3) {
            if (v == 0x14 && args == 4) native = (arg[0] << 6 | arg[1] << 4 | arg[2] << 2 | arg[3]) & 0x80;
            args = 0;
        }
        return;
    }
    switch (v) {
    case 0xFF:
        ++resets;
        streaming = native = args = 0;
        pad_say(0xFA, ack);
        pad_say(0xAA, ack + 300 * MS);
        pad_say(0x00, ack + 300 * MS + 500);
        return;
    case 0xF6: native = 0; streaming = 0; args = 0; break;
    case 0xF5: streaming = 0; break;
    case 0xF4: streaming = 1; args = 0; next_byte = now + 3 * MS; break;
    case 0xE6: args = 0; break;
    case 0xE8: case 0xF3: pad_cmd = v; if (v == 0xE8 && args >= 4) args = 0; break;
    case 0xE9: {
        int q = args == 4 ? arg[0] << 6 | arg[1] << 4 | arg[2] << 2 | arg[3] : -1;
        static const u8 id[3] = { 0x02, 0x47, 0x17 }, model[3] = { 0, 0, 0x80 }, caps[3] = { 0x80, 0x47, 0x02 };
        const u8 *r = q == 0 ? id : q == 3 ? model : q == 2 ? caps : 0;
        int i;
        pad_say(0xFA, ack);
        for (i = 0; i < 3; ++i) pad_say(r ? r[i] : 0, ack + 300 * (i + 1));
        args = 0;
        return;
    }
    default: break;
    }
    pad_say(0xFA, ack);
}

/* the pad's own reports: 40 or 80 a second, a byte every 0.9 ms */
static int report_byte(void)
{
    static u8 abs6[6] = { 0x80, 0x55, 0x40, 0xC0, 0x55, 0x55 };
    static int way = 3;
    int n = native ? 6 : 3, b;

    if (native) b = abs6[packet_pos] | ((packet_pos == 0 || packet_pos == 3) ? pad_buttons & 3 : 0);
    else b = packet_pos == 0 ? 0x08 | pad_buttons : 1;
    if (++packet_pos == n) {
        packet_pos = 0;
        abs6[4] += way;
        if (abs6[4] < 8 || abs6[4] > 0xF0) way = -way;
        next_byte = now + 15 * MS;
    } else next_byte = now + 900 + (pause_at && packet_pos == pause_at ? 300 * MS : 0);
    last_pad_byte = now;
    return b;
}

static void take_byte(void)
{
    u8 v = ibf_byte;
    int c = pending;

    ibf = 0;
    if (ibf_port == 0x64) {
        pending = -1;
        if (v == 0xA7) adis = 1;
        else if (v == 0xA8) adis = 0;
        else if (v == 0xAD) {
            kdis = 1;
            if (++begun == fault_from) fault_at += accesses;
        }
        else if (v == 0xAE) kdis = 0;
        else if (v == 0xD4) pending = v;
        else bad("a command the design does not have");
        return;
    }
    pending = -1;
    if (c == 0xD4) {
        adis = 0;
        pad_byte_in(v);
    } else bad("a byte written to the keyboard");
}

static void press(void)
{
    int i;

    code = (u8)(code % 0x35 + 1);
    for (i = 0; i < 2; ++i) {
        if (keyn == 64 || nsent == KEYS) return;
        keyq[keyn].byte = i ? code | 0x80 : code;
        keyq[keyn++].at = now;
        sent_at[nsent] = now;
        sent[nsent++] = i ? code | 0x80 : code;
    }
}

static void devices(void)
{
    if (typing && now >= next_key) {
        press();
        next_key = now + 37 * MS;
    }
    if (ibf && now >= ibf_at && now >= stuck_until) take_byte();
    if (!on_wire && keyn && !kdis && !obf) {
        on_wire = 1;
        wire = keyq[0].byte;
        wire_at = now + 1100;
        memmove(keyq, keyq + 1, sizeof(keyq[0]) * --keyn);
    }
    if (obf) {
        if (obf_aux && now - unread > 1000 * MS && now > stuck_until + 1000 * MS && !quiet_end) bad("a byte of the pad waits for a second");
        return;
    }
    if (on_wire && now >= wire_at) {
        on_wire = 0;
        obf = 1;
        obf_aux = 0;
        obf_byte = wire;
        irr1 = 1;
    } else if (!adis && now >= stuck_until) {
        if (late_at && now >= late_at) {
            obf_byte = 0xFA;
            late_at = 0;
        } else if (padn && padq_at[0] <= now) {
            obf_byte = padq[0];
            memmove(padq, padq + 1, --padn);
            memmove(padq_at, padq_at + 1, sizeof(clk) * padn);
        } else if (!padn && streaming && moving && now >= next_byte) obf_byte = (u8)report_byte();
        else return;
        obf = obf_aux = 1;
        irr12 = 1;
        unread = now;
    }
}

static void strike(void);
static void step_time(unsigned us)
{
    now += us;
    devices();
}

static u8 read60(void)
{
    obf = 0;
    return obf_byte;
}

/* the timer chip: channel 0 in mode 2 or 3 */
static u32 divisor = 65536;
static int mode3, latched, pit_still;
static u8 latch[3];

u8 inb(u16 port)
{
    u8 v = 0xFF;

    ++accesses;
    if (fault_at && begun >= fault_from && accesses == fault_at) strike();
    step_time(1);
    switch (port) {
    case 0x64: v = (u8)((obf ? 1 : 0) | (ibf ? 2 : 0) | (obf && obf_aux ? 0x20 : 0) | 0x14); break;
    case 0x60:
        if (!in_interrupt && obf && !obf_aux) bad("a key read by this driver");
        v = read60();
        break;
    case 0x21: v = mask1 ? 2 : 0; break;
    case 0x40: v = latched ? latch[3 - latched--] : 0; break;
    }
    return v;
}

void outb(u16 port, u8 v)
{
    ++accesses;
    if (fault_at && begun >= fault_from && accesses == fault_at) strike();
    if (port == 0x21) {
        mask1 = v >> 1 & 1;
        step_time(1);
        return;
    }
    if (port == 0x43) {
        clk c = pit_still ? 0 : now * 1193 / 1000;
        u32 place = (u32)(c % divisor), count;

        if (v != 0xC2) bad("a write to the timer chip");
        count = mode3 ? divisor - (place * 2) % divisor : divisor - place;
        latch[0] = (u8)(mode3 ? 0x36 : 0x34);
        latch[1] = (u8)count;
        latch[2] = (u8)(count >> 8);
        latched = 3;
        step_time(1);
        return;
    }
    if (port == 0x60 || port == 0x64) {
        if (ibf) bad("written over a byte the controller had not taken");
        if (port == 0x60 && pending != 0xD4 ) bad("a data byte with no command before it");
        ibf = 1;
        ibf_port = port;
        ibf_byte = v;
        ibf_at = now + 3;
    }
    step_time(1);
}

/* ---- Windows ---- */
static struct { u8 cb[8192]; } vmspace[3];
#define VM(n) ((u32)(size_t)vmspace[n].cb)
static struct crs clients[3];
static u8 low[0x110000];
static int focus;               /* the machine with the mouse */
static u32 current_vm;
static u32 timer_due, timer_on, event_on, dos_event_on[3];
static int event_waits, timer_late, no_timeout, no_event, no_irq, vkd_mouse = 1, other_input, enhanced_usb = 1;
static int critical;

/* VKD's own mouse: three bytes a packet */
static int late_off;                    /* another driver of the port in the place of VKD, after so many trips */
static u8 vkd_bytes[3];
static int vkd_n;
static int vkd_packets, vkd_fill;

static int own_reset;                   /* of the pad while Windows' own driver has it: VKD counts its two bytes in */

static void vkd_irq12(void)
{
    if (!obf || !obf_aux) {
        bad("an IRQ 12 without a byte of the pad went on");
        return;
    }
    vkd_bytes[vkd_n++ % 3] = read60();
    if (vkd_n % 3 == 0) {
        const u8 *p = vkd_bytes;
        ++vkd_packets;
        if (late_off || own_reset) ;    /* another driver's count, which finds its place itself */
        else if (p[0] == 0xFA || (p[0] & 0xC8) != 0x08) bad("VKD's count of three is broken");
        else if (p[1] == 0xFA || p[2] == 0xFA) ++vkd_fill;
        else if (p[1] != 1 || p[2] != 1) bad("VKD's packet is broken");
    }
}

static void interrupts(void)
{
    while (iflag && !in_interrupt && ((irr1 && !mask1) || (irr12 && !mask12))) {
        in_interrupt = 1;
        iflag = 0;
        if (irr1 && !mask1) {
            irr1 = 0;
            if (obf && !obf_aux) {
                u8 b = read60();
                if (ngot == KEYS) exit(3);
                got[ngot] = b;
                if (ngot < nsent && b != sent[ngot]) bad("a key lost, doubled or out of order");
                if (ngot < nsent) {
                    clk from = sent_at[ngot] > excuse ? sent_at[ngot] : excuse;
                    if (now - from < (clk)1 << 60 && now > from && now - from > slowest) slowest = now - from;
                    if (now > from && now - from > key_most) bad("a key took too long");
                }
                ++ngot;
            } else if (obf) bad("VKD's IRQ 1 read a byte of the pad");
        } else {
            irr12 = 0;
            if (lap_hwint(12)) vkd_irq12();
        }
        in_interrupt = 0;
        iflag = 1;
        off_since = now;
        devices();
    }
}

static void set_if(int v)
{
    if (in_interrupt) return;
    if (iflag && !v) off_since = now;
    if (!iflag && v) {
        clk off = now - off_since;
        /* What is left out is the time the controller stood still with a byte of the pad waiting:
           its interrupt would come before the keyboard's, so none is let in. The sweep counts it. */
        if (stood_from && stood_from < now && stuck_until > off_since && off > 60 * MS) {
            clk from = stood_from > off_since ? stood_from : off_since, to = stuck_until < now ? stuck_until : now;
            if (to - from > stood_off) stood_off = to - from;
            off -= to - from;
        }
        if (off > off_most) off_most = off;
    }
    iflag = v;
    if (v) interrupts();
}

u32 irq_save(void) { int was = iflag; if (!in_interrupt) set_if(0); return (u32)was; }
void irq_restore(u32 f) { if (!in_interrupt) set_if((int)f); }
void __cdecl lap_let_in(void)
{
    if (in_interrupt) bad("interrupts let in from inside one");
    set_if(1);
    step_time(1);
    interrupts();
    set_if(0);
}

/* ---- the services of VMM, VPICD, VKD and VMD ---- */
u32 __cdecl vmm_sys_vm(void) { return VM(0); }
u32 __cdecl vmm_cur_vm(void) { return current_vm; }
u32 __cdecl vmm_system_time(void) { return (u32)(now / MS); }
u32 __cdecl vmm_version(void) { return 0x030A; }
static u32 timers;
u32 __cdecl vmm_set_timeout(u32 ms, void *func, u32 ref)
{
    (void)func;
    (void)ref;
    if (no_timeout) return 0;
    timer_due = (u32)(now / MS) + ms + timer_late;
    return timer_on = 7 + (++timers & 0xFF);
}
void __cdecl vmm_cancel_timeout(u32 h)
{
    if (h < 7) bad("a timeout cancelled that is not there");
    if (h == timer_on) timer_on = 0;    /* else the one before it, given up for this one */
}
void __cdecl vmm_cancel_priority_event(u32 e, u32 vm)
{
    if (e == 9) event_on = 0;
    else if (e == 8) {
        u32 *on = &dos_event_on[(vm - VM(0)) / sizeof(vmspace[0])];

        if (!*on) bad("a DOS session's event cancelled that has begun");
        *on = 0;
    }
}
u32 __cdecl vmm_hook_v86_int(u32 n, void *f) { (void)f; return n == 0x15 ? 0 : (u32)-1; }
u32 __cdecl lap_queue_event(u32 vm)
{
    if (vm != VM(0)) bad("an event of another machine");
    if (no_event == 2) return event_waits = 9;      /* given, and held back */
    if (no_event) return 0;
    return event_on = 9;
}
u32 __cdecl lap_queue_dos_event(u32 vm) { dos_event_on[(vm - VM(0)) / sizeof(vmspace[0])] = 1; return 8; }
int __cdecl lap_install_idle(void) { return 1; }
int __cdecl lap_irq_busy(u32 irq) { return irq == 12 && vkd_mouse; }
u32 __cdecl vpicd_virtualize(struct vid *v) { return no_irq || v->irq != 12 ? 0 : 12; }
void __cdecl vpicd_phys_eoi(u32 h) { if (h != 12) bad("an EOI of another line"); }
void __cdecl vpicd_unmask(u32 h) { (void)h; }
void __cdecl vpicd_force_default(u32 h) { (void)h; bad("IRQ 12 given up"); }
u32 __cdecl vmd_mouse_owner(void) { return VM(focus); }
u32 __cdecl lap_cb_alloc(u32 size) { if (size > 4096) bad("too much for each machine"); return 4096; }
void __cdecl vmm_save_client(struct crs *s, struct crs *c) { *s = *c; }
void __cdecl vmm_restore_client(struct crs *s, struct crs *c) { *c = *s; }
static int in_pm;
void __cdecl lap_begin_pm(struct crs *c) { in_pm = 1; if (critical) bad("nested execution at a critical exit"); (void)c; }
void __cdecl lap_begin_v86(struct crs *c) { in_pm = 0; if (critical) bad("nested execution at a critical exit"); (void)c; }
void __cdecl lap_timer_thunk(void) { }
void __cdecl thk_hwint(void) { }
void __cdecl thk_int15(void) { }
u32 __cdecl plat_get_version(u32 *caps) { *caps = 0; return 0; }

static int late_input;                  /* WINUSB.386, with its protected mode entry alone */
#define LAP_SEG 0x1000
#define USB_SEG 0x2000
#define MOUSE_AT 0x400

void __cdecl lap_exec_int(u32 number, struct crs *c)
{
    if (number == 0x15) c->eflags &= vkd_mouse ? ~1UL : ~0UL;
    else if ((u16)c->eax == 0x1684) {
        u16 id = (u16)c->ebx;
        c->es = (u16)((other_input && id == 0x3D34) || (late_input && in_pm && id == 0x3D34) || (enhanced_usb && in_pm && id == 0x6D40) ? 0x3000 : 0);
        c->edi = 0;
    } else if ((c->eax >> 8 & 0xFF) == 0xC5) {
        c->eax |= 0xFF;
        c->ebx = 0x4452;
        c->ecx = 0x504C;
        c->es = LAP_SEG;
        c->edi = 0x100;
    } else if ((c->eax >> 8 & 0xFF) == 0xC0) {
        c->eax |= 0xFF;
        c->ebx = 0x4452;
        c->ecx = 0x5543;
        c->es = USB_SEG;
        c->edi = 0x20;
    }
}

/* the I2C client (rdculavi.c has a model of its own, lapvxi.c): here it reports what the
   scenario tells it, from its poll in the System VM's event */
static int i2c_there, i2c_on, i2c_btn, i2c_move, i2c_polls;
int lap_i2c_start(u32 vm, u32 version, u32 caps) { (void)vm; (void)version; (void)caps; return i2c_on = i2c_there; }
int lap_i2c_serving(void) { return i2c_on; }
int lap_i2c_stop_pending(void) { return 0; }
void lap_i2c_close(void) { i2c_on = 0; }
void lap_i2c_stop(void) { i2c_on = 0; }
void lap_i2c_exit(void) { i2c_on = 0; }
static int i2c_agains, keys_waiting, keys_sent, keys_left;
void lap_i2c_again(void) { ++i2c_agains; }
/* the keyboard's part is lapvxy.c's */
void lap_keys_start(int on) { (void)on; }
static int keys_wanted;
int lap_keys_wanted(void) { return keys_wanted; }
int lap_keys_wait(void) { return keys_waiting; }
void lap_keys_lights(void) { }
static u32 keys_ended;
void lap_keys_ended(u32 vm) { keys_ended = vm; }
static int keys_held, i2c_reads;
void lap_i2c_read(void) { if (in_interrupt) bad("the I2C bus from inside an interrupt"); if (i2c_on) ++i2c_reads; }
int lap_keys_held(void) { return keys_held; }
void lap_keys_send(void)
{
    if (in_interrupt) bad("keys for VKD from inside an interrupt");
    keys_waiting = 0;
    ++keys_sent;
}
void lap_keys_leave(u32 vm) { (void)vm; keys_waiting = 0; ++keys_left; }
void lap_i2c_poll(void)
{
    static int told;

    if (in_interrupt) bad("the I2C bus from inside an interrupt");
    if (!i2c_on) return;
    ++i2c_polls;
    if (i2c_btn != told || i2c_move) lap_i2c_mouse(i2c_move, 0, 0, 0, i2c_btn);
    told = i2c_btn;
}

/* the Windows mouse driver, as rdcumous.asm takes the calls */
static int calls, ready, lost, clicks, wins, moves;
static unsigned win_btn, win_pad;
static int i2c_calls;
void __cdecl lap_call_far(u32 seg, u32 off, struct crs *c)
{
    unsigned di = (u16)c->edi, btn = c->ecx & 0xFF;

    if (seg != 0x47 || off != 0x1234) bad("a call elsewhere");
    ++calls;
    if (di == 2) ++ready, win_btn = 0;
    else if (di == 4) ++lost, win_btn = 0;
    else {
        if (!i2c_there) {
            if (!(di & 8)) bad("a report without the pad's mark");
            if ((c->ecx >> 8 & 0xFF) != btn) bad("the pad's buttons are not all of them");
        } else if ((c->ecx >> 8 & 0xFF) & ~btn) bad("a button of the pad's that is not named");
        win_pad = c->ecx >> 8 & 0xFF;
        if (!(di & 8)) ++i2c_calls;
        if (btn & ~win_btn) ++clicks;
        win_btn = btn;
        if (c->eax & 0xFFFF || c->ebx & 0xFFFF) ++moves;
        ++wins;
    }
}

/* a DOS session's handler */
static int dos_calls;
static unsigned dos_btn;
static int dos_dies, dos_others;
void __cdecl lap_call_dos(u32 seg, u32 off, struct crs *c, const u16 *words)
{
    (void)c;
    if (seg == 0x5000 && off == 0x20) {
        ++dos_others;
        return;
    }
    if (seg != 0x5000 || off != 0x10) bad("a DOS handler elsewhere");
    if (dos_dies) {
        dos_dies = 0;
        lap_control(0x0B, VM(1));       /* the machine ends inside its handler */
        if (keys_ended != VM(1)) bad("the keyboard's part is not told of a machine that ends");
    }
    ++dos_calls;
    dos_btn = words[0] & 7;
}

/* ---- the machine goes on ---- */
static void idle_ms(unsigned ms)
{
    clk end = now + ms * MS;

    while (now < end) {
        step_time(100);
        if (iflag) interrupts();
        if (timer_on && (s32)((u32)(now / MS) - timer_due) >= 0) {
            timer_on = 0;
            lap_timer();
        } else if (!timer_on) lap_idle(VM(0));
        if (event_on) {
            event_on = 0;
            lap_event(VM(0), &clients[0]);
        }
        if (dos_event_on[1]) {
            dos_event_on[1] = 0;
            lap_dos_event(VM(1), &clients[1]);
        }
    }
}

static u32 pm(u32 ax, u32 bx, u32 cx, u32 dx)
{
    struct crs c;

    memset(&c, 0, sizeof(c));
    c.eax = ax;
    c.ebx = bx;
    c.ecx = cx;
    c.edx = dx;
    lap_pm(VM(0), &c);
    return c.eax & 0xFFFF;
}

static void strike(void)
{
    if (!strcmp(fault, "key")) press();
    else if (!strcmp(fault, "keys")) press(), press();
    else if (!strncmp(fault, "stuck", 5)) {
        unsigned long ms = strtoul(fault + 5, 0, 10);
        stuck_until = excuse = now + ms * MS;
        stood_from = obf && obf_aux ? now : 0;
    } else if (!strcmp(fault, "silent")) pad_mode = 1;
    else if (!strcmp(fault, "noreset")) pad_mode = 2;
    else if (!strcmp(fault, "late")) pad_mode = 3;
    else if (!strcmp(fault, "lateonce")) pad_mode = 5, late = 1;
    else if (!strcmp(fault, "halfreset")) pad_mode = 4;
    else if (!strcmp(fault, "staleirq")) {       /* an IRQ 1 whose byte is not there */
        if (!iflag && !in_interrupt) irr1 = 1;
    }
    else if (!strcmp(fault, "padreset")) {
        if (!native && streaming && !adis) own_reset = 1;
        native = streaming = 0;
        pad_say(0xAA, 400 * MS);
        pad_say(0x00, 400 * MS + 500);
    }
}

static void windows(void)
{
    static const u8 rdcb[20] = { 'R', 'D', 'C', 'B', 8, 0, 20, 0, 0xC0, 0, 0xE0, 3, 1, 0, 0, 0x20 };

    memset(vmspace, 0, sizeof(vmspace));
    *(u32 *)(VM(0) + 4) = *(u32 *)(VM(1) + 4) = (u32)(size_t)low;
    *(struct crs **)(VM(0) + 8) = &clients[0];
    *(struct crs **)(VM(1) + 8) = &clients[1];
    current_vm = VM(0);
    *(u32 *)(low + (LAP_SEG << 4) + 0x100 + LAP_FLAGS) = LAP_PAD;
    *(u32 *)(low + (LAP_SEG << 4) + 0x100 + LAP_NOTE) = LAP_NOTE_MARK;
    *(u16 *)(low + (LAP_SEG << 4) + 0x100 + LAP_NOTE + 4) = 0x90;
    memcpy(low + (USB_SEG << 4) + 0x20, rdcb, sizeof(rdcb));
    /* VKD's Device_Init: a plain mouse at 40 a second, its port on */
    low[(LAP_SEG << 4) + 0x90] = kdis = owed;
    streaming = 1;
    native = adis = 0;
    typing = 1;
    next_key = now + 5 * MS;
    lap_control(0, VM(0));
    lap_control(1, VM(0));
    idle_ms(50);
    for (; shift; --shift) {            /* another place in VKD's packet as ours begins */
        step_time(1);
        interrupts();
    }
    lap_control(2, VM(0));
    idle_ms(30);
}

static void enable(void)
{
    if (pm(1, 0x4D50, 0x47, 0x1234) != 1) bad("the registration is not taken");
}

static int ours(void) { return native && streaming; }
static int theirs(void) { return !native && streaming && !adis; }

static void expect(int good, const char *text)
{
    if (!good) bad(text);
}

/* Windows ends as it should, and VKD's reset at System_Exit is left out: DOS's opening
   follows and takes the pad from whatever is there. */
static void end(void)
{
    lap_control(4, VM(0));
    idle_ms(20);
    lap_control(5, VM(0));
    if (!*fault) expect(theirs() || adis, "Windows ends and the pad is not given back");
    typing = 0;
    timer_on = 0;
    quiet_end = 1;
    while (now < stuck_until) step_time(1000);
    set_if(1);
    for (int i = 0; i < 400; ++i) {
        step_time(1000);
        interrupts();
        if (i == 60) lap_control(6, VM(0));
    }
}

static void sc_plain(void)              /* taken, used, given back, taken again, Windows ends */
{
    moving = 1;
    windows();
    enable();
    idle_ms(1500);
    if (!*fault) expect(ours() && ready == 1 && wins > 20, "the pad is not taken");
    pad_buttons = 1;
    idle_ms(100);
    if (!*fault) expect(win_btn == 1, "no button");
    pm(2, 0, 0, 0);
    pad_buttons = 0;
    if (!*fault) expect(theirs(), "the pad is not given back at Disable");
    idle_ms(300);
    if (!*fault) expect(vkd_packets > 10, "Windows' own mouse does not move");
    enable();
    idle_ms(1500);
    if (!*fault) expect(ours() && ready == 2, "the pad is not taken again");
    end();
}

static void sc_lost(void)               /* the pad resets itself; a resume */
{
    moving = 1;
    windows();
    enable();
    idle_ms(1200);
    pad_buttons = 2;
    idle_ms(60);
    /* only as this driver's: one that cuts VKD's packet short breaks its count by itself */
    if (!ours() || adis || ibf) {
        end();
        return;
    }
    native = streaming = 0;
    pad_buttons = 0;
    padn = packet_pos = 0;
    pad_say(0xAA, 450 * MS);
    pad_say(0x00, 450 * MS + 500);
    for (int i = 0; i < 4000 && !lost && ready == 1 && adis == 0 && win_btn; ++i) idle_ms(1);
    if (!*fault) expect(ready == 1 && !win_btn, "the button stays down until the pad is there again");
    idle_ms(4000);
    if (!*fault) expect(ours() && win_btn == 0, "a pad that reset itself is not taken again");
    native = streaming = 0;
    lap_power(2);
    idle_ms(1200);
    if (!*fault) expect(ours(), "no set-up after a resume");
    end();
}

static void sc_dos(void)                /* a DOS session with and without a BIOS handler */
{
    struct crs c;
    struct { u16 flags, wheel; s16 dx, dy; s8 dz; u8 btn, seq, ev; u16 x, y; } *box =
        (void *)(low + (USB_SEG << 4) + 0x20 + 0x3E0);
    u8 header[20];
    int n;

    moving = 1;
    windows();
    enable();
    idle_ms(1200);
    pad_buttons = 1;
    idle_ms(100);
    focus = 1;
    idle_ms(100);
    if (!*fault) {
        expect(win_btn == 0, "Windows keeps a button as it loses the mouse");
        expect(box->btn == 1 && box->seq, "INT 33h gets no report");
    }
    pad_buttons = 0;
    idle_ms(100);
    if (!*fault) expect(box->btn == 0, "INT 33h keeps a button");
    memset(&c, 0, sizeof(c));
    c.eax = 0xC207;
    c.es = 0x5000;
    c.ebx = 0x10;
    lap_int15(VM(1), &c);
    c.eax = 0xC200;
    c.ebx = 0x100;
    lap_int15(VM(1), &c);
    pad_buttons = 2;
    idle_ms(100);
    if (!*fault) expect(dos_calls > 2 && dos_btn == 2, "a DOS handler gets no packet");
    focus = 0;
    pad_buttons = 0;
    idle_ms(100);
    if (!*fault) expect(dos_btn == 0, "a DOS session keeps a button");
    focus = 1;
    idle_ms(50);
    pm(2, 0, 0, 0);
    idle_ms(100);
    lap_dos_post(VM(1), 5, 0, 0, 1);
    c.eax = 0xC207;
    c.ebx = 0x20;
    lap_int15(VM(1), &c);
    idle_ms(50);
    if (!*fault) expect(!dos_others, "a new handler gets the old one's click");
    c.ebx = 0x10;
    lap_int15(VM(1), &c);
    dos_dies = 1;
    n = dos_calls;
    lap_dos_post(VM(1), 1000, 0, 0, 0);
    idle_ms(50);
    expect(dos_calls == n + 1, "a session's handler is called after its end");
    memcpy(header, low + (USB_SEG << 4) + 0x20, sizeof(header));
    low[(USB_SEG << 4) + 0x20 + 10] = low[(USB_SEG << 4) + 0x20 + 11] = header[10] = header[11] = 0;
    lap_dos_find_int33(USB_SEG, 0x20);
    lap_dos_post(VM(1), 7, 7, 0, 3);
    expect(!memcmp(header, low + (USB_SEG << 4) + 0x20, sizeof(header)), "the USB driver's header written over");
    end();
}

static void sc_late(void)               /* another driver of the port, found at the registration */
{
    late_input = 1;
    key_most = 900 * MS;
    moving = 1;
    windows();
    if (late_off) {                     /* the watch has turned the port off before */
        for (int i = 0; i < late_off; ++i) {
            mask12 = 1;
            idle_ms(700);
            mask12 = 0;
            if (!*fault) expect(adis, "the watch without a mouse driver");
            if (i + 1 < late_off) idle_ms(2500);
        }
        pm(1, 0x4D50, 0x47, 0x1234);
        idle_ms(100);
        if (!*fault) expect(!adis, "the port stays off for another driver of it");
        streaming = 1;
        native = 0;
        padn = packet_pos = vkd_n = vkd_packets = 0;
        idle_ms(3000);
        if (!*fault) expect(vkd_packets > 10, "another driver's packets are taken away");
        end();
        if (!*fault) expect(theirs() && !adis, "the port of another driver is touched after a trip");
        return;
    }
    if (pm(1, 0x4D50, 0x47, 0x1234) != 0xFFFF && !*fault) bad("taken beside another driver of the port");
    idle_ms(500);
    mask12 = 1;                         /* its own silence is not to be mended */
    idle_ms(700);
    if (!*fault) expect(theirs() && !adis, "the port of another driver is touched");
    mask12 = 0;
    end();
    if (!*fault) expect(theirs() && !adis, "or as Windows ends");
}

static void sc_lateoff(void) { late_off = 1; sc_late(); }
static void sc_lateshut(void) { late_off = 3; sc_late(); }

static void sc_noreset(void)            /* the first take fails with a button down */
{
    moving = 1;
    pad_buttons = 1;
    windows();
    idle_ms(200);
    pad_mode = 2;
    enable();
    idle_ms(1500);
    expect(!ours(), "a pad that does not answer its reset is taken");
    if (!*fault) expect(lost, "no word of it");
    expect(wins > 0, "no report that lets the button go");
    if (!*fault) expect(!win_btn, "the button stays down");
    pad_mode = 0;
    pad_buttons = 0;
    idle_ms(1000);
    end();
}

static void sc_crash(void)              /* System_Exit alone, and Sys_Critical_Exit alone */
{
    moving = 1;
    windows();
    enable();
    idle_ms(1200);
    lap_control(5, VM(0));
    typing = 0;
    idle_ms(200);
    if (!*fault) expect(theirs() || adis, "the port is on with the pad in its own protocol");
    critical = 1;
    lap_control(6, VM(0));
    if (!*fault) expect(adis || (ibf && ibf_byte == 0xA7), "the port is left on with nobody to read it");
    idle_ms(200);
    while (stuck_until && now < stuck_until + 10 * MS) step_time(1000);
    if (stuck_until) {                  /* DOS's opening of the port drops a byte of the pad that */
        if (obf && obf_aux && adis) read60();   /* waits, and ends with an AEh */
        kdis = 0;
        excuse = now;
    }
    idle_ms(200);
}

static void sc_pause(void)              /* the pad stands still inside a packet of VKD's */
{
    int n;

    moving = 1;
    windows();
    for (n = 1; n < 3; ++n) {
        pause_at = n;
        for (int i = 0; vkd_n % 3 != n && i < 2000; ++i) idle_ms(1);    /* a silent pad: never */
        enable();
        idle_ms(200);
        pause_at = 0;
        idle_ms(1300);
        if (!*fault) expect(ours(), "the pad is not taken in a pause");
        pm(2, 0, 0, 0);
        idle_ms(300);
        if (!*fault) expect(theirs(), "the pad is not given back after a pause");
    }
    end();
}

static void sc_alone(void)              /* VMM gives no timeout, and later no event */
{
    key_most = 600 * MS;
    moving = 1;
    windows();
    enable();
    idle_ms(1200);
    if (!*fault) expect(ours(), "the pad is not taken");
    no_timeout = 1;
    enable();
    if (!*fault) expect(timer_on, "the watch is given up and no other is to be had");
    idle_ms(1000);
    if (!*fault) expect(theirs() && lost, "the pad is kept without a timeout to watch it, or no word of it");
    mask12 = 1;                         /* and nobody reads: the idle look sees it */
    idle_ms(700);
    if (!*fault) expect(adis, "no look without a timeout");
    mask12 = 0;
    no_timeout = 0;
    idle_ms(61000);
    enable();
    idle_ms(1500);
    if (!*fault) expect(ours(), "the pad is not taken again");
    pad_buttons = 1;
    idle_ms(100);
    no_timeout = no_event = 1;          /* neither: the pad goes back, and its button waits */
    idle_ms(500);
    no_event = 0;
    idle_ms(300);
    if (!*fault) expect(!win_btn, "a button let go stays down with no timeout to ask for the event");
    pad_buttons = 0;
    no_timeout = 0;
    idle_ms(61000);
    enable();
    idle_ms(1500);
    if (!*fault) expect(ours(), "the pad is not taken a third time");
    pad_buttons = 1;
    idle_ms(100);
    no_event = 1;
    pad_buttons = 0;
    idle_ms(100);
    moving = 0;
    idle_ms(100);
    no_event = 0;
    idle_ms(100);
    if (!*fault) expect(!win_btn, "a button let go without an event stays down");
    focus = 1;                          /* the mouse goes to a session and back, the pad still */
    moving = 1;
    pad_buttons = 1;
    idle_ms(100);
    moving = 0;
    focus = 0;
    idle_ms(100);
    if (!*fault) expect(!(low[(USB_SEG << 4) + 0x20 + 0x3E0 + 9] & 1), "a session without the mouse keeps a button");
    pad_buttons = 0;
    moving = 1;
    idle_ms(100);
    end();
}

static void sc_i2c(void)                /* an I2C pad beside the PS/2 one, and alone */
{
    int alone;

    i2c_there = 1;
    moving = 1;
    windows();
    enable();
    idle_ms(1200);
    if (!*fault) expect(ours() && i2c_polls > 50, "the I2C pad is not read beside the other");
    i2c_btn = 1;
    i2c_move = 3;
    pad_buttons = 2;
    idle_ms(100);
    if (!*fault) expect(win_btn == 3 && win_pad == 2, "the two pads' buttons");
    pad_buttons = 0;
    idle_ms(100);
    if (!*fault) expect(win_btn == 1 && !win_pad, "the I2C pad's button is not kept");
    i2c_move = moving = 0;              /* no report of either tells the button again */
    native = streaming = 0;             /* the PS/2 pad is lost: a message, and the button again */
    padn = packet_pos = 0;
    lap_power(2);
    idle_ms(1500);
    if (!*fault) expect(ours() && win_btn == 1, "a message about the pad takes the I2C pad's button");
    moving = 1;
    if (!*fault) expect(i2c_agains == 1, "the I2C devices are not told of the end of a suspend");
    i2c_on = 0;
    idle_ms(100);
    if (!*fault) expect(!win_btn, "an I2C pad that goes leaves its button");
    pm(2, 0, 0, 0);
    i2c_btn = i2c_move = 0;
    i2c_on = 1;
    /* no pad on the port for this driver: it answers for the I2C one alone */
    alone = pm(1, 0x4D50, 0x47, 0x1234);
    if (!*fault) expect(alone == 1, "the port's answer beside an I2C pad");
    idle_ms(1500);
    end();
}

static void sc_i2conly(void)
{
    i2c_there = 1;
    no_irq = 1;                         /* IRQ 12 is not to be had: the PS/2 side stays Windows' */
    keys_wanted = 1;
    moving = 1;
    windows();
    expect(pm(1, 0x4D50, 0x47, 0x1234) == 0, "an I2C pad alone is not served from now on");
    i2c_btn = 1;
    i2c_move = 2;
    idle_ms(200);
    expect(win_btn == 1 && i2c_calls > 5 && !win_pad, "no report of the I2C pad");
    expect(vkd_packets > 5 && theirs(), "Windows' own mouse beside it");
    i2c_btn = i2c_move = 0;
    idle_ms(100);
    expect(!win_btn, "the I2C pad's button stays");
    keys_waiting = 1;                   /* a release VKD had no room for, the keyboard gone */
    i2c_on = 0;
    idle_ms(100);
    expect(!keys_waiting, "a key that waits is left");
    expect(!i2c_reads, "the timeout reads beside the event");
    i2c_on = keys_held = 1;             /* VKD waits for a key inside a call: no event comes */
    no_event = 2;
    i2c_reads = keys_sent = 0;
    idle_ms(100);
    expect(i2c_reads > 5 && keys_sent > 5, "no key while VKD waits for one");
    keys_held = 0;                      /* another machine has the critical section, and waits */
    keys_sent = i2c_polls = i2c_reads = 0;
    idle_ms(200);
    expect(i2c_reads > 5 && !i2c_polls && keys_sent > 5, "no key while another machine has the critical section");
    no_event = 0;
    event_on = event_waits;
    idle_ms(100);
    i2c_reads = 0;
    idle_ms(100);
    timer_late = 55;                    /* Windows 3.0 may give no more */
    idle_ms(600);
    timer_late = 0;
    idle_ms(100);
    expect(!i2c_reads, "the timeout goes on beside the event");
    no_timeout = 1;
    i2c_polls = 0;
    idle_ms(300);
    expect(i2c_polls > 5, "no poll where there is no timeout");
    no_timeout = 0;
    idle_ms(100);
    end();
}

static void sc_critical(void)
{
    moving = 1;
    windows();
    enable();
    idle_ms(1200);
    typing = 0;
    critical = 1;
    irq_save();
    lap_control(6, VM(0));
    timer_on = 0;
    set_if(1);
    quiet_end = 1;
    idle_ms(100);
    if (!*fault) expect(adis, "the port is left on at a critical exit");
}

static void sc_deaf(void)               /* nobody reads: IRQ 12 never comes, in V and in X */
{
    int n, had;

    key_most = 600 * MS;                /* half a second is VKD's for a byte of the pad */
    moving = 1;
    windows();
    for (n = 0; n < 3; ++n) {           /* VKD left inside a packet, after 1 byte, 2 and 3 */
        clk from = now;
        while (now - from < 200 * MS && vkd_n % 3 != (n + 1) % 3) {
            step_time(20);
            interrupts();
        }
        mask12 = 1;
        idle_ms(700);
        if (!*fault) expect(adis, "a byte VKD does not take holds the controller");
        mask12 = 0;
        idle_ms(1300 + 60000 * (n == 1));
        had = vkd_packets;
        idle_ms(200);
        if (!*fault) expect(theirs() && vkd_packets > had + 3, "Windows' mouse does not come back");
    }
    if (!*fault) enable();              /* two trips more within the minute, and it is refused */
    else (void)pm(1, 0x4D50, 0x47, 0x1234);
    idle_ms(61000);
    if (!*fault) expect(ours(), "the pad is not taken after a trip");
    for (n = 0; n < 3; ++n) {
        pad_buttons = 1;
        idle_ms(40);
        mask12 = 1;
        idle_ms(150);
        if (!*fault) expect(adis && !win_btn, "a trip keeps the port on or a button down");
        pad_buttons = 0;
        mask12 = 0;
        idle_ms(1800);
        if (!*fault) expect(n == 2 ? adis : ours(), "after a trip");
    }
    end();
}

static void sc_clock(void)              /* a wait is as long as asked, at any place of the count */
{
    static const u32 us[] = { 2, 20, 50, 300, 1000, 5000 };
    unsigned n, i;

    if (!lap_clock_init()) bad("no clock");
    for (n = 0; n < 3000; ++n) {
        clk from = now;
        i = n % 6;
        lap_stall(us[i]);
        if (now - from < us[i]) bad("a wait too short");
        if (now - from > us[i] + 60 + us[i] / 4) bad("a wait too long");
        step_time(n * 7 % 113);
    }
    for (n = 0; n < 100; ++n) {         /* a key pressed at the very end comes too */
        step_time(1000);
        interrupts();
    }
}

static const struct { const char *name; void (*run)(void); } scenarios[] = {
    { "plain", sc_plain }, { "lost", sc_lost }, { "dos", sc_dos }, { "crash", sc_crash }, { "late", sc_late }, { "lateoff", sc_lateoff }, { "lateshut", sc_lateshut }, { "failed", sc_noreset },
    { "critical", sc_critical }, { "i2c", sc_i2c }, { "i2conly", sc_i2conly }, { "pause", sc_pause }, { "alone", sc_alone }, { "deaf", sc_deaf }, { "clock", sc_clock },
};

/* A run is lapvxd SCENARIO [FAULT AT] [name=value ...]; it prints one line. */
int main(int argc, char **argv)
{
    int i, s = -1;

    for (i = 0; i < (int)ARRAY_SIZE(scenarios); ++i)
        if (argc > 1 && !strcmp(argv[1], scenarios[i].name)) s = i;
    if (s < 0) return 2;
    for (i = 2; i < argc; ++i) {
        char *v = strchr(argv[i], '=');
        if (v) {
            unsigned long n = strtoul(v + 1, 0, 0);
            *v = 0;
            if (!strcmp(argv[i], "divisor")) divisor = n;
            else if (!strcmp(argv[i], "mode3")) mode3 = n;
            else if (!strcmp(argv[i], "verbose")) verbose = n;
            else if (!strcmp(argv[i], "still")) pit_still = n;
            else if (!strcmp(argv[i], "from")) fault_from = n;
            else if (!strcmp(argv[i], "owed")) owed = n;
            else if (!strcmp(argv[i], "shift")) shift = n;
        } else if (i + 1 < argc) {
            fault = argv[i];
            fault_at = strtoul(argv[++i], 0, 10);
        }
    }
    scenarios[s].run();
    /* whatever happened: every key has come, unless the controller stands still */
    if (stuck_until <= now) {
        if (ngot != nsent) bad("keys missing at the end");
        if (kdis) bad("the keyboard is off at the end");
    }
    /* a pad that says nothing to its F4h: that one wait, 30 ms by the
       driver's count, is without interrupts */
    if (off_most > (stuck_until ? 60 : pad_mode || late ? 45 : 12) * MS) bad("interrupts off for too long");
    if (!*fault && scenarios[s].run != sc_crash && scenarios[s].run != sc_critical && scenarios[s].run != sc_clock &&
        !(theirs() || adis))
        bad("Windows ends with the pad in its own protocol and its port on");
    if (failure) printf("FAIL %s\n", failure);
    else printf("ok accesses %lu off %llu slowest %llu packets %d fill %d ready %d lost %d wins %d stood %llu\n",
                accesses, off_most, slowest, vkd_packets, vkd_fill, ready, lost, wins, stood_off);
    return failure ? 1 : 0;
}
