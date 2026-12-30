/* SPDX-License-Identifier: GPL-2.0-or-later */
/* A serial touch screen in RDCULAP.BIN (design record 0062, section 8): the switch, the port
   (rdculapt.c), the bytes out of the real-mode ring through rdc-winhid's parser, the fit, the
   raw positions for RDCULAPC.EXE, and the pointer as one more source of the event ring's reader.
   Written new in rdc-usb-dos. */
#define LAP_NAMES
#include "core.h"
#include "winring.h"
#include "rdculapg.h"
#include "rdculapu.h"
#include "rdculapt.h"
#include "rdchcrc.h"
#include "rdculaps.h"

#define SER_SOURCE      0x30            /* of the ring reader's sources, beside the module's 11h */
#define SER_JUNK_MS     10000           /* bytes for so long and no report: not such a screen */
#define SER_LOOK_MS     40
#define SER_PLACED_MS   100             /* two timer ticks from the pointer's move to the press */
#ifndef SER_LOW                         /* the host test has a memory of its own */
#define SER_LOW(address) ((volatile u8 *)(address))
#endif
#define BIOS_PORTS      ((volatile u16 *)SER_LOW(0x400))
#define TICKS           (*(volatile u32 *)SER_LOW(0x46C))

static volatile struct rdculap_ser *srb;
static volatile u8 *settings;
static volatile u16 *settings_seq;
static struct twport_setting setting;
static struct twport port;
static struct twfeed feed;
static unsigned bases[4], debug;
static u8 name[LAP_NAME_SIZE];
static u8 pending, placed, placed_route, held, capture, raw_down, hold, beat, count;
static struct twfeed_out next;
static u32 placed_ms, look_ms, junk_ms, good, beat_tick;
static u8 junk;
static u16 fit_seq;
static u8 fit_seen, fitted;
static s32 q[6];

int tw_stricmp(const char *a, const char *b)
{
    for (;; ++a, ++b) {
        u8 x = (u8)*a, y = (u8)*b;
        if (x >= 'A' && x <= 'Z') x += 'a' - 'A';
        if (y >= 'A' && y <= 'Z') y += 'a' - 'A';
        if (x != y || !x) return x - y;
    }
}

/* "COMn,controller[,rate][,IRQn]" up to a space or a slash. Nonzero where it is right. */
static int parse(const char *p)
{
    char word[16];
    unsigned part = 0, n;
    u32 value;

    setting.proto = 0;
    setting.baud = 0;
    for (;; ++part) {
        for (n = 0; *p && *p != ',' && *p != ' ' && *p != '\t' && *p != '/'; ++p) {
            if (n == sizeof(word) - 1) return 0;
            word[n++] = *p;
        }
        word[n] = 0;
        for (value = 0, n = 0; word[n] >= '0' && word[n] <= '9' && n < 6; ++n)
            value = value * 10 + (u32)(word[n] - '0');
        if (!part) {
            if ((word[0] | 0x20) != 'c' || (word[1] | 0x20) != 'o' || (word[2] | 0x20) != 'm' ||
                word[3] < '1' || word[3] > '4' || word[4]) return 0;
            setting.com = (u8)(word[3] - '0');
            setting.irq = (u8)(setting.com & 1 ? 4 : 3);
        } else if (n && !word[n]) {
            if (setting.baud || value < 300 || value > 38400UL || 115200UL % value) return 0;
            setting.baud = value;
        } else if ((word[0] | 0x20) == 'i' && (word[1] | 0x20) == 'r' && (word[2] | 0x20) == 'q') {
            for (value = 0, n = 3; word[n] >= '0' && word[n] <= '9' && n < 5; ++n)
                value = value * 10 + (u32)(word[n] - '0');
            if (n == 3 || word[n] || value < 3 || value > 11 || value == 6 || value == 7 || value == 8) return 0;
            setting.irq = (u8)value;
        } else {
            int proto = tw_ser_proto(word);
            if (proto <= TW_SER_AUTO || setting.proto) return 0;
            setting.proto = (u8)proto;
        }
        if (*p != ',') break;
        ++p;
    }
    if (!setting.proto) return 0;
    if (!setting.baud) setting.baud = tw_ser_baud(setting.proto);
    return 1;
}

/* The switch in the line's tail: what follows "/SERIAL:", or NULL. */
static const char *find(const char *s)
{
    static const char want[] = "SERIAL:";
    unsigned i;

    for (; s && *s; ++s) {
        if (*s != '/' && *s != '-') continue;
        for (i = 0; want[i] && (s[1 + i] & ~0x20) == (want[i] & ~0x20); ++i) {}
        if (!want[i]) return s + 1 + i;
    }
    return 0;
}

/* The port and its line (struct twport_io). */

static unsigned io_in(void *ctx, unsigned at) { (void)ctx; return inb((u16)at); }
static void io_out(void *ctx, unsigned at, unsigned v) { (void)ctx; outb((u16)at, (u8)v); }
static u16 pic(unsigned irq) { return (u16)(irq < 8 ? 0x21 : 0xA1); }
static volatile u32 *vector(unsigned irq)
{
    return (volatile u32 *)SER_LOW(4UL * (irq < 8 ? 8 + irq : 0x68 + irq));
}

static int io_free(void *ctx, unsigned irq)
{
    (void)ctx;
    return (inb(pic(irq)) & (1U << (irq & 7))) != 0;
}

static int io_open(void *ctx, unsigned irq, unsigned base)
{
    (void)ctx;
    srb->base = (u16)base;
    srb->irq = (u8)irq;
    srb->head = srb->tail = 0;
    srb->err = srb->fired = 0;
    srb->count = 0;
    srb->ier = 0;
    /* A program that has taken the vector since, as MS-DOS's stacks do, passes to our handler
       or does not: the interrupt that has to come next tells it. */
    if (!srb->old || *vector(irq) == srb->old) {
        srb->old = *vector(irq);
        *vector(irq) = srb->vector;
    }
    srb->state = SER_ON;
    outb(pic(irq), (u8)(inb(pic(irq)) & ~(1U << (irq & 7))));
    return 0;
}

static void io_close(void *ctx, unsigned irq)
{
    (void)ctx;
    outb(pic(irq), (u8)(inb(pic(irq)) | (1U << (irq & 7))));
    srb->state = SER_OFF;
    if (*vector(irq) == srb->vector) {
        *vector(irq) = srb->old;
        srb->old = 0;
    }
}

static int io_fired(void *ctx) { (void)ctx; return srb->fired; }
static unsigned long io_ms(void *ctx)
{
    (void)ctx;
    plat_udelay(100);                   /* lets the interrupt in: this wait yields */
    return plat_ms();
}

static const struct twport_io io = {
    0, io_in, io_out, io_free, io_open, io_close, io_fired, io_ms
};

static int claim(void)
{
    unsigned short table[4];
    unsigned i;
    int result;

    for (i = 0; i < 4; ++i) {
        table[i] = BIOS_PORTS[i];
        /* below 100h are the PC's own controllers, the keyboard's among them, and the last
           registers of one near the top would be there again: a damaged table */
        if (table[i] < 0x100 || table[i] > 0xFFF8) table[i] = 0;
        if (i == setting.com - 1U || !table[i] || (i & 1 ? 3 : 4) != setting.irq) continue;
        /* COM1 with COM3, COM2 with COM4: one line, and an interrupt of the other would be lost */
        if (inb((u16)(table[i] + 1)) & 0x0F) return TWPORT_IN_USE;
    }
    /* taken again: the port it was, whatever the table says by now */
    if (bases[setting.com - 1]) table[setting.com - 1] = (u16)bases[setting.com - 1];
    result = twport_claim(&port, &io, &setting, table, debug);
    if (result != TWPORT_OK) return result;
    bases[setting.com - 1] = port.base;
    srb->ier = port.set_ier;
    srb->com = setting.com;
    if (BIOS_PORTS[setting.com - 1] == port.base) BIOS_PORTS[setting.com - 1] = 0;
    twfeed_init(&feed, setting.proto);
    pending = placed = junk = 0;
    good = 0;
    return TWPORT_OK;
}

/* The fit of this screen, when the settings have moved. */
static void fits(void)
{
    u8 fit_name[LAP_NAME_SIZE], record[64];
    const volatile u8 *places;
    s32 before[6];
    int was = fitted;
    unsigned i, k;

    if (!settings || (*settings_seq & 1) || (fit_seen && *settings_seq == fit_seq)) return;
    fit_seq = *settings_seq;
    fit_seen = 1;
    for (k = 0; k < 6; ++k) before[k] = q[k];
    fitted = 0;
    places = settings + 510;            /* the calibration places follow the payload (rdchpeer.h) */
    for (i = 0; i < LAP_SCREENS && !fitted; ++i) {
        for (k = 0; k < LAP_NAME_SIZE; ++k) fit_name[k] = settings[LAP_FIT_NAMES + i * LAP_NAME_SIZE + k];
        for (k = 0; k < 64; ++k) record[k] = places[i * 64 + k];
        if (!lap_same_name(fit_name, name) || record[4] != 2 || record[5] ||
            lap_fit_check(fit_name, record) != (fit_name[LAP_NAME_CHECK] | (unsigned)fit_name[LAP_NAME_CHECK + 1] << 8))
            continue;
        for (k = 0; k < 6; ++k) {       /* rdc-winhid's calib.h: each below 32768 in magnitude */
            const u8 *b = record + 8 + 4 * k;
            q[k] = (s32)((u32)b[0] | (u32)b[1] << 8 | (u32)b[2] << 16 | (u32)b[3] << 24);
        }
        fitted = 1;
    }
    srb->fitted = fitted;
    /* A finger on the glass is not moved by a new fit. The count moves for the keyboard's
       settings too (rdculapy.c): the same fit again holds nothing. */
    for (k = 0; k < 6 && was && fitted && before[k] == q[k]; ++k) ;
    if (was != fitted || (fitted && k < 6)) hold = held;
}

/* rdch_cal_apply_affine's axis with a rounding of its own: 1/8192 of the sum (calib.c, CAL_Q). */
static u16 axis(const s32 *c, unsigned x, unsigned y)
{
    s32 v = ((c[0] * (s32)x) >> 2) + ((c[1] * (s32)y) >> 2) + ((c[2] * 65535L) >> 2);

    v = (v + 1024) >> 11;
    return (u16)(v < 0 ? 0 : v > 65535L ? 65535L : v);
}

/* A decoded position: to the program that reads it raw, or to the pointer. */
static void position(const struct twfeed_out *out)
{
    raw_down = out->down;
    if (hold) {
        if (out->down) return;
        hold = 0;
        if (!held) return;              /* what was held has still to be let go */
    } else if (capture) {
        volatile u8 *p = settings + LAP_SERIAL + LAP_SER_SAMPLE;
        p[LAP_S_X] = (u8)out->x;
        p[LAP_S_X + 1] = (u8)(out->x >> 8);
        p[LAP_S_Y] = (u8)out->y;
        p[LAP_S_Y + 1] = (u8)(out->y >> 8);
        p[LAP_S_FLAGS] = (u8)((out->down ? LAP_S_DOWN : 0) | LAP_ASK_SERIAL << LAP_S_SCREEN);
        p[LAP_S_COUNT] = ++count;
        return;
    }
    next = *out;
    if (fitted) {
        next.x = axis(q, out->x, out->y);
        next.y = axis(q + 3, out->x, out->y);
    }
    pending = 1;
}

static int tell(unsigned down)
{
    struct win_event_entry e;
    u8 *p = (u8 *)&e;
    unsigned i;

    for (i = 0; i < sizeof(e); ++i) p[i] = 0;
    e.kind = WIN_RING_ABS;
    e.source = SER_SOURCE;
    e.buttons = (u8)down;
    e.x = next.x;
    e.y = next.y;
    return rdchring_give(&e);
}

/* Nonzero where nothing waits. The pointer goes to a touch first and is pressed there two timer
   ticks later: in Windows 3.1 a tap whose press came with the motion, or a tick after it, opened
   no menu; one whose press came two ticks after it did. */
static int give(u32 now)
{
    if (!pending) return 1;
    if (next.down && !held && !placed) {
        if (!tell(0)) return 0;
        placed = 1;
        placed_ms = now;
        placed_route = (u8)pointer_route();
    }
    if (placed && placed_route != pointer_route()) {
        placed = 0;                     /* the new reader has not seen the pointer go there */
        return 0;
    }
    if (placed && now - placed_ms < SER_PLACED_MS) return 0;
    if (!tell(next.down)) return 0;
    held = next.down;
    pending = placed = 0;
    return 1;
}

static void let_go(void)
{
    next.down = placed = 0;
    pending = held;                     /* a press that was not given yet goes with it */
}

/* RDCULAPC.EXE, as the module has it for its screens (rdculapis.c). */
static void asked(void)
{
    u32 tick = TICKS;
    u8 now;

    if (!settings) return;
    if (settings[LAP_BEAT] != beat || tick < beat_tick) {
        beat = settings[LAP_BEAT];
        beat_tick = tick;
    }
    now = (u8)((settings[LAP_ASK] == LAP_ASK_SERIAL || settings[LAP_ASK] == LAP_ASK_ANY) &&
               tick - beat_tick < LAP_LEASE_TICKS);
    if (now == capture) return;
    capture = now;
    hold = raw_down;
    let_go();
}

static void state_is(u8 state)
{
    unsigned i;

    if (!settings) return;
    settings[LAP_SERIAL + LAP_SER_STATE] = state;
    for (i = 0; i < LAP_NAME_SIZE; ++i)
        settings[LAP_SERIAL + LAP_SER_NAME + i] = state ? name[i] : 0;
}

/* The port is given up until the next start; the line is silent already or is made so. */
static void drop(int ours)
{
    if (ours) twport_release(&port, &io);
    port.open = 0;
    srb->state = SER_DROPPED;
    state_is(0);
    raw_down = 0;
    let_go();
}

void lap_serial_poll(void)
{
    struct twfeed_out out;
    u32 now;
    unsigned tail;

    if (!srb || (!port.open && !held && !pending)) return;
    if (!port.open) {
        give(plat_ms());
        return;
    }
    now = plat_ms();
    fits();
    asked();
    if (srb->state != SER_ON) {         /* the handler has silenced a line that did not rest */
        port.open = 0;
        drop(0);
    } else if (now - look_ms >= SER_LOOK_MS) {
        look_ms = now;
        if (twport_lost(&port, &io)) drop(0);
        else if (junk && now - junk_ms >= SER_JUNK_MS) drop(1);
    }
    while (port.open) {
        if (!give(now)) break;
        if (srb->err) {
            srb->err = 0;
            srb->tail = srb->head;
            if (!junk) { junk = 1; junk_ms = now; }
            if (twfeed_fault(&feed, &out)) position(&out);
            continue;
        }
        tail = srb->tail;
        if (tail == srb->head) {
            if (twfeed_tick(&feed, now, &out)) {
                position(&out);
                continue;
            }
            break;
        }
        if (!junk) { junk = 1; junk_ms = now; }
        srb->tail = (u16)((tail + 1) & (SER_RING - 1));
        if (twfeed_byte(&feed, srb->ring[tail], 0, now, &out)) position(&out);
        if (feed.ser.good != good) {
            good = feed.ser.good;
            junk = 0;
        }
    }
    give(now);
}

void lap_serial_release(void)
{
    if (!srb) return;
    twport_release(&port, &io);         /* nothing, where it was given up before */
    port.open = 0;
    /* Another program had set it: not ours any more. Where our interrupts are still on in it, the
       first one to come ends them (rdculapu.inc, ser_left), under Windows too. */
    if (srb->state == SER_ON) {
        srb->state = SER_DROPPED;
        state_is(0);
    }
    if (held) pointer_release_ring();
    pending = placed = held = raw_down = hold = 0;
}

void lap_serial_again(void)
{
    if (!srb || srb->result != SER_R_TAKEN || port.open || srb->state == SER_DROPPED) return;
    if (claim() != TWPORT_OK) {
        srb->state = SER_DROPPED;
        state_is(0);
    }
}

void lap_serial_init(volatile struct rdculap_ser *block, const char *options,
                     volatile unsigned char *payload, volatile unsigned short *seq, unsigned debug_port)
{
    const char *text = find(options);
    int result;

    if (!text) return;
    srb = block;
    settings = payload;
    settings_seq = seq;
    debug = debug_port;
    if (!parse(text)) {
        block->result = SER_R_WRONG;
        srb = 0;
        return;
    }
    name[0] = LAP_KIND_SERIAL;
    name[1] = setting.com;
    name[2] = setting.proto;
    name[4] = (u8)setting.baud;
    name[5] = (u8)(setting.baud >> 8);
    result = claim();
    block->com = setting.com;
    if (result != TWPORT_OK) {
        block->result = (u8)(SER_R_CLAIM + result);
        srb = 0;
        return;
    }
    block->result = SER_R_TAKEN;
    fits();
    state_is(1);
}
