/* SPDX-License-Identifier: GPL-2.0-or-later */
/* DOS PS/2 adapter for the XMS core. Derived from src/dos/platdos.c.
   The real-mode loader serializes entry with interrupts disabled. */
#include "core.h"
#include "dosaux.h"
#include "usb.h"
#include "rdculaph.h"
#include "kbcoutcome.h"
#include "rdculapg.h"
#include "rdchmod11.h"
#include "rdchpeer.h"
#include "rdculapk.h"
#include "rdculapy.h"
#include "rdculapu.h"
#include "rdcupit.h"
#include <stddef.h>

/* The mailbox RDCUMOUS.DRV reads in the control block, at these places (record 0058,
   section 7): a pinned header that moves one stops the build. */
typedef char mailbox_offsets[offsetof(struct wincb, flags) == 12 &&
    offsetof(struct wincb, wheel_ctl) == 300 && offsetof(struct wincb, mb_dx) == 304 &&
    offsetof(struct wincb, mb_dy) == 306 && offsetof(struct wincb, mb_dz) == 308 &&
    offsetof(struct wincb, mb_btn) == 309 && offsetof(struct wincb, mb_flags) == 311 &&
    offsetof(struct wincb, mb_absx) == 2042 && offsetof(struct wincb, mb_absy) == 2044 ? 1 : -1];

#define POLL_RING_BASELINE 1
#define SHUTDOWN_COMMIT 4
#define SHUTDOWN_PREPARE 8
#define SHUTDOWN_NEUTRAL 16
#define SHUTDOWN_RESTART 32     /* the PC restarts */
#define SHUTDOWN_RING_ONLY 2 /* FN_SHUTDOWN argument in rdchdrv.asm */
#define AUX_ROUTE_UNVERIFIED 2 /* aq_routes in rdchdrv.asm */
#define AUX_IRQ_MASK   0x10
#define CASCADE_MASK   0x04
#define CCB_AUX_IRQ    0x02
#define CCB_AUX_MASK   0x22
#define CCB_KBD_DISABLE 0x10
#define CBF_NOSTICK 0x00080000UL     /* /NOSTICKSCROLL (rdch386host.c) */
#define CBF_ENHPAD 0x00400000UL      /* RDCULAP.386 may take this pad over (rdchdrv.asm) */
#define CBF_PEER 0x00800000UL        /* RDCUDOS.SYS publishes the pointer (rdculapx.inc) */
#define CBF_NOPORT 0x01000000UL      /* the aux port is not this driver's any more (rdculapx.inc) */
#define CBF_PEER33 0x04000000UL      /* INT 33h is RDCUDOS.SYS's own now (rdculap.asm) */
#define CBF_PEERWIN 0x02000000UL     /* a Windows driver reads RDCUDOS.SYS's mailbox (rdculapx.inc) */
#define AUX_OWNER_FLAGS (CBF_VXD | CBF_AUXBIOS | CBF_AUXWIN | CBF_MBOX | CBF_WINSTD)

static u8 enh_pad;                  /* no /NOENHTP */

extern void ps2tp_carry_buttons(unsigned buttons);
extern void ps2tp_input_lost(void);
extern int kbc_end_checked(u8 ccb, int aux_int);
#ifndef DOS_BIOS_LOCKS
#define DOS_BIOS_LOCKS (*(volatile const u8 *)0x417)
#endif
#ifndef DOS_VECTOR
#define DOS_VECTOR(number) (*(volatile const u32 *)((number) * 4UL))
#define DOS_VECTOR_OPCODE(address) (*(volatile const u8 *)(address))
#endif

struct dos_aux_replay {
    u32 mouse_vector, owner_flags;
    u8 head, tail;
    u8 bytes[256];
    u8 routes;      /* the loader's route check, published before each call */
    u8 cbgen, mbgen; /* lifetime of the callback and mailbox consumers */
    u8 reset, loss, loss_epoch; /* loss is one plus the dropped count modulo three */
    u32 bios_tsc[2];
    u8 epoch[WIN_AUXQ];
    u8 delivered;   /* last level actually sent to the BIOS callback */
    u8 device_id;   /* BIOS C204h result */
    u8 chain;       /* the way of IRQ 12, from the loader (CHAIN_*) */
    u8 ask;         /* set here: the pad may be asked by F4h (rdculapq.inc) */
    u32 tsc[WIN_AUXQ]; /* TSC / 1024 at which each raw byte arrived */
    u8 off;         /* a program's BIOS call has switched the pad's reports off; the loader
                       clears it after a call here that has written to the controller */
    u8 owes;        /* aux_rollback_pending, for lap_entry (rdculapx.inc) */
};

/* rdculapq.inc: it comes to the loader; a new handler has it; the pad was asked; no answer */
enum { CHAIN_OK, CHAIN_NEW, CHAIN_ASKED, CHAIN_LOST };

u32 plat_mode = PM_DOS;
struct wincb *cb;
static volatile struct rdch_peer_block *peer;
static struct rdch_peer_evidence peer_evidence[2];
const struct rdch_peer_evidence *rdch_peer_latest_evidence;

static struct dos_aux_replay *aux_replay(void)
{
    return (struct dos_aux_replay *)((u8 *)cb + WIN_DOSOFF + sizeof(struct windos));
}


static u32 ms_base;
static volatile u32 *irq0_n;     /* the loader's count of IRQ0s */
static const volatile u8 *irq12_found;  /* IRQ 12's mask bit before the loader's kbk_open */
static volatile u8 *kb_give_up;         /* set: the loader stands the driver down */
struct pointer_motion { s32 dx, dy, dz; };
static struct pointer_motion pad_motion, ring_motion;
#define OUTPUT_LEVELS 8
static u8 output_levels[OUTPUT_LEVELS], output_pad[OUTPUT_LEVELS];
static u8 output_first, output_count;
static int level_from_pad;
static int mail_absolute, output_route, pointer_paused, mail_after_exit;
static u8 output_cbgen, output_mbgen;
static struct {
    s16 dx, dy;
    s8 dz;
    u8 buttons, flags;
} paused_mail;
static u32 m_buttons, m_last_buttons;
/* the last position of a touch screen on the aux port, in 1/64 mickeys */
static struct { int x, y, carry_x, carry_y, seeded; } pad_abs;
static int m_dirty;
static u8 pointer_buttons[RDCH_POINTER_PAD + 1];
static const volatile struct rdch_plat_link *plat_link;

static unsigned pointer_level(unsigned slot, unsigned buttons)
{
    unsigned i;

    for (i = 0; i <= RDCH_POINTER_PAD; ++i)
        if (i != slot) buttons |= pointer_buttons[i];
    return buttons;
}


static int scr_on;
static u16 com_port;

/* /S: the log also goes to the text screen (BIOS data area cursor, scrolling), so a hang
   on a machine without a serial port shows its last step */
static void scr_putc(char c)
{
    volatile u8 *bda = (volatile u8 *)0x400;
    volatile u16 *vram;
    u8 mode = bda[0x49], page = bda[0x62];
    u32 cols = *(volatile u16 *)(bda + 0x4A), rows = (u32)bda[0x84] + 1, col, row, i, pos;
    u16 crtc;
    if (mode != 2 && mode != 3 && mode != 7) return;
    if (cols < 40 || cols > 132 || page > 7) return;
    if (rows < 25 || rows > 60) rows = 25;
    vram = (volatile u16 *)((mode == 7 ? 0xB0000UL : 0xB8000UL) + *(volatile u16 *)(bda + 0x4E));
    col = bda[0x50 + page * 2];
    row = bda[0x51 + page * 2];
    if (row >= rows) row = rows - 1;
    if (c == '\r') {
        col = 0;
    } else if (c == '\n') {
        row++;
    } else {
        vram[row * cols + col] = (u16)(0x0700 | (u8)c);
        if (++col >= cols) {
            col = 0;
            row++;
        }
    }
    if (row >= rows) {
        for (i = 0; i < (rows - 1) * cols; i++) vram[i] = vram[i + cols];
        for (i = 0; i < cols; i++) vram[(rows - 1) * cols + i] = 0x0720;
        row = rows - 1;
    }
    bda[0x50 + page * 2] = (u8)col;
    bda[0x51 + page * 2] = (u8)row;
    crtc = *(volatile u16 *)(bda + 0x63);
    if (crtc != 0x3D4 && crtc != 0x3B4) return;
    pos = row * cols + col + (*(volatile u16 *)(bda + 0x4E) >> 1);
    outb(crtc, 0x0E);
    outb((u16)(crtc + 1), (u8)(pos >> 8));
    outb(crtc, 0x0F);
    outb((u16)(crtc + 1), (u8)pos);
}

void plat_putc(char c)
{
    if (c == '\n') plat_putc('\r');
    if (scr_on) scr_putc(c);
    if (com_port) {
        int i;
        for (i = 0; i < 20000 && !(inb((u16)(com_port + 5)) & 0x20); i++) ;
        outb(com_port, (u8)c);
    }
    outb(0xE9, (u8)c);
}

static u32 bios_ticks(void)
{
    return *(volatile u32 *)0x46C;
}

/* milliseconds from the TSC. The BIOS tick count is not usable: timer interrupts are
   lost while the core runs with interrupts disabled. */
u32 plat_ms(void)
{
    return ms_base + rdcu_pit_ms();
}

/* A call into the image runs with interrupts off. A wait that has made it last
   YIELD_MS returns to the loader, which lets the pending interrupts in and calls
   back (rdculape.asm). Only waits for the pad's answers yield: the short ones between a
   command and its data byte (kbc_wait_in) stay together. */
#define YIELD_MS 1     /* as short as the clock reads: a serial port's bytes wait */
extern void __cdecl core_yield(void);
static u32 seg_ms;

void plat_udelay(u32 us)
{
    rdcu_pit_stall(us);
    if (us >= 50 && rdcu_pit_ms() - seg_ms >= YIELD_MS) {
        rdcu_pit_leave();
        core_yield();
        rdcu_pit_enter();
        seg_ms = rdcu_pit_ms();
    }
}

/* the clock's two lines of log, asked for by /V */
void rdcu_log(const char *s)
{
    if (cb->opts & OPT_VERBOSE) while (*s) plat_putc(*s++);
}

void rdcu_logu(u32 v)
{
    char d[11];
    int n = 10;

    d[10] = 0;
    do d[--n] = (char)('0' + v % 10); while (v /= 10);
    rdcu_log(d + n);
}

/* ---- 8042 injection queue, drained by RDCULAP.SYS in real mode ----
   The control block holds 20 entries; more wait here (a burst of keys, a mouse packet
   stream) and move up whenever the driver has drained some: no byte is dropped, so no key
   release is lost. */
#define KQ2LEN 256
static u16 kq2[KQ2LEN];
static u16 kq2_head, kq2_tail;

static int kq_hw_space(void)
{
    int used = (cb->kq_head - cb->kq_tail + WIN_KQLEN) % WIN_KQLEN;
    return WIN_KQLEN - 1 - used;
}

static void kq_move(void)
{
    while (kq2_tail != kq2_head && kq_hw_space() > 0) {
        cb->kq[cb->kq_head] = kq2[kq2_tail];
        cb->kq_head = (u8)((cb->kq_head + 1) % WIN_KQLEN);
        kq2_tail = (u16)((kq2_tail + 1) % KQ2LEN);
    }
}

static void kq_put(u8 cmd, u8 data)
{
    u16 nh;
    kq_move();
    if (kq2_head == kq2_tail && kq_hw_space() > 0) {
        cb->kq[cb->kq_head] = (u16)(((u16)cmd << 8) | data);
        cb->kq_head = (u8)((cb->kq_head + 1) % WIN_KQLEN);
        return;
    }
    nh = (u16)((kq2_head + 1) % KQ2LEN);
    if (nh == kq2_tail) return;
    kq2[kq2_head] = (u16)(((u16)cmd << 8) | data);
    kq2_head = nh;
}

/* The keys of an I2C keyboard (rdculapy.c). */
unsigned kq_waiting(void)
{
    return (unsigned)((kq2_head - kq2_tail + KQ2LEN) % KQ2LEN) + (unsigned)(WIN_KQLEN - 1 - kq_hw_space());
}

void kq_key(u8 byte) { kq_put(KY_OURS, byte); }

int kq_all_in(void)
{
    kq_move();
    return kq2_head == kq2_tail;
}

static int clamp(s32 v, s32 lim)
{
    if (v > lim) return (int)lim;
    if (v < -lim) return (int)-lim;
    return (int)v;
}

/* Mouse wheel -> arrow keys. Windows 1.0x / 2.x and their programs (and plain DOS software)
   predate the wheel and have no scroll message, but they do respond to the cursor keys, so a
   wheel notch is injected as a few Up / Down key strokes into the 8042 the same way the USB
   keyboard is. A DOS program that understands the INT 33h wheel API turns this off for itself
   (cb->wheel_ctl bit 0) and reads the wheel directly instead. */
/* Keep a controller transaction's saved keyboard prefix ahead of
   synthetic wheel input even if the previous owner masks IRQ 1. */

/* BIOS C2h consumers share the bridge. Only the core can own the aux port. */
static u8 aux_ccb, aux_master_mask, aux_slave_mask, aux_reacquire;
static u8 aux_state;                /* 0 not ours, 1 touchpad on PS/2 */
static u8 aux_probed, aux_wastp;    /* probed once; a touchpad was found */
static u8 aux_bioscnt, aux_dirty;
static u8 aux_epoch, aux_relative, aux_rel_count, aux_rel[3];
static u8 aux_enabling, aux_rel_skip, aux_discard;
int (*kbc_aux_frame_pending)(void);
static u8 aux_parked, aux_restore_pending, aux_restore_byte, aux_replay_retry;
static u8 aux_rollback_pending, aux_refused, aux_no_io, pad_release_pending;
static u8 aux_unverified;

#define RESUME_APM 4           /* paired with rdculap.asm */
enum aux_release_reason { AUX_HANDOVER, AUX_PARK, AUX_LIVE_FALLBACK };
/* DOS handed its aux route to Windows. On return an enabled aux route is
   the one DOS left or the one Windows left for it, not a foreign one, while
   the route checks still hold; aux_ccb keeps the bits found before DOS. */
static u8 aux_left;
static u32 aux_retry_ms;
static u32 aux_at; /* arrival time of the raw byte being decoded */
/* Controller cleanup left by a failed begin or close is retried no more
   than once a second; each attempt can wait out the IBF bounds. */
static u32 kbc_cleanup_ms;
static u8 kbc_cleanup_wait;
static u32 aux_bios_ms, aux_check_ms, aux_good0, aux_bad0;
/* Another program's IRQ 12 handler passes nothing on: the pad is a plain mouse for it, until
   the vector changes, and after the second such handler until the next start. */
static u8 chain_lost, chain_fails, chain_was, chain_forced, chain_tries, chain_wait, chain_bios;
static u32 chain_ms, chain_bios_ms;
#define CHAIN_FAILS 2

static struct wincbx *cbx(void)
{
    return (struct wincbx *)((u8 *)cb + WIN_CBSIZE);
}

/* Attribute the unflushed remainder after combining the two sources. */
static void motion_used(s32 *pad, s32 *ring, s32 remaining)
{
    if (remaining >= 0) {
        if (*ring < 0) *ring = 0;
        if (*ring > remaining) *ring = remaining;
    } else {
        if (*ring > 0) *ring = 0;
        if (*ring < remaining) *ring = remaining;
    }
    *pad = remaining - *ring;
}

static void clear_motion(struct pointer_motion *motion)
{
    motion->dx = motion->dy = motion->dz = 0;
}

/* A full queue leaves the latest aggregate in m_buttons. Promote it
   before the next ring transition can be admitted. */
static int stage_level(unsigned delivered)
{
    unsigned next = (output_first + output_count) % OUTPUT_LEVELS;
    unsigned last = (next + OUTPUT_LEVELS - 1) % OUTPUT_LEVELS;

    if (m_buttons == (output_count ? output_levels[last] : delivered)) return 1;
    if (output_count == OUTPUT_LEVELS) {
        if (output_route != RDCH_POINTER_MBOX || !level_from_pad || !output_pad[last])
            return 0;
        /* A pad update can coalesce only the newest pad-owned level. */
        output_levels[last] = (u8)m_buttons;
        if (output_levels[last] == output_levels[(last + OUTPUT_LEVELS - 1) % OUTPUT_LEVELS])
            --output_count;
    } else {
        output_levels[next] = (u8)m_buttons;
        output_pad[next] = (u8)level_from_pad;
        ++output_count;
    }
    return 1;
}

static unsigned take_level(void)
{
    unsigned level = output_levels[output_first];

    output_first = (u8)((output_first + 1) % OUTPUT_LEVELS);
    --output_count;
    return level;
}

static void aux_packets(void)
{
    struct wincbx *x = cbx();
    int z4 = x->psize == 4;
    int explorer = aux_replay()->device_id == 4;
    if (!(cb->flags & CBF_AUXBIOS) || !x->cbfn) {
        clear_motion(&pad_motion);
        clear_motion(&ring_motion);
        m_dirty = 0;
        m_last_buttons = m_buttons;
        return;
    }
    stage_level(m_last_buttons);
    while ((output_count || m_dirty) &&
           ((x->phead + 1) & (WIN_AUXPK - 1)) != x->ptail) {
        s32 mx = pad_motion.dx + ring_motion.dx;
        s32 my = pad_motion.dy + ring_motion.dy;
        s32 mz = pad_motion.dz + ring_motion.dz;
        int dx = clamp(mx, 255), dy = clamp(-my, 255);
        int dz = clamp(-mz, explorer ? 7 : 127);
        u8 *p = x->pk[x->phead];
        if (output_count) m_last_buttons = take_level();
        p[0] = (u8)(0x08 | (m_last_buttons & 7) |
                    (dx < 0 ? 0x10 : 0) | (dy < 0 ? 0x20 : 0));
        p[1] = (u8)dx;
        p[2] = (u8)dy;
        p[3] = z4 ? (u8)(explorer ? dz & 0x0F : dz) : 0;
        x->phead = (u8)((x->phead + 1) & (WIN_AUXPK - 1));
        mx -= dx;
        my += dy;
        mz = z4 ? mz + dz : 0;
        motion_used(&pad_motion.dx, &ring_motion.dx, mx);
        motion_used(&pad_motion.dy, &ring_motion.dy, my);
        motion_used(&pad_motion.dz, &ring_motion.dz, mz);
        stage_level(m_last_buttons);
        m_dirty = mx || my || mz;
    }
}

/* A reset interrupts framing even if the previous report was incomplete. */
static void aux_reset_boundary(u8 epoch)
{
    if (epoch == aux_epoch) return;
    aux_epoch = epoch;
#if PS2_FAM_VMMOUSE
    ps2tp_stop_abs();               /* the BIOS reset the mouse: it is relative */
#endif
    aux_relative = 1;
    aux_rel_count = aux_rel_skip = aux_discard = 0;
    pointer_deliver(RDCH_POINTER_PAD, 0, 0, 0, 0, 0);
}

/* plat_ms() of the arrival IRQ 12 stamped on a queued byte: the count of IRQ0s then. */
static u32 aux_arrived(u32 stamp)
{
    return plat_ms() - (*irq0_n - stamp) * 55UL;
}

/* a byte of the pad taken from kbc.c: the watch's progress */
static int glue_read(u32 ms)
{
    int b = kbc_read(1, ms);

    if (b >= 0) kbk_taken();
    return b;
}

/* kbc_io with that count, for the pad code */
/* the time check inside the probe: a start's budget spent, a trip or a stand-down ends
   the set-up. A reset and a disable still go out, so that the pad can be left quiet. */
static int glue_refused(u8 c)
{
    return c != 0xFF && c != 0xF5 && !kbk_may_take();
}

static int glue_cmd(u8 c) { return glue_refused(c) ? -1 : kbc_io.cmd(c); }
static int glue_once(u8 c) { return glue_refused(c) ? -1 : kbc_io.once(c); }
static const struct ps2io glue_io = { glue_cmd, glue_read, glue_once };

static void aux_input(u8 b)
{
    int dx, dy;
    unsigned status;

    if (aux_discard) return;
    if (aux_rel_skip) {
        --aux_rel_skip;
        return;
    }
    if (!aux_relative) {
        ps2tp_byte_at(b, aux_at);
        return;
    }
    /* IBM PS/2 pointing device data report: bit 3 marks the first byte;
       the status byte holds the ninth (sign) bits. DOS Y grows down. */
    if (!aux_rel_count && !(b & 8)) return;
    aux_rel[aux_rel_count++] = b;
    if (aux_rel_count != 3) return;
    aux_rel_count = 0;
    status = aux_rel[0];
    dx = status & 0x40 ? 0 : (int)aux_rel[1] - (status & 0x10 ? 256 : 0);
    dy = status & 0x80 ? 0 : (status & 0x20 ? 256 : 0) - (int)aux_rel[2];
    pointer_deliver(RDCH_POINTER_PAD, dx, dy, 0, status & 7, 1);
}

/* The IRQ queue may straddle a BIOS reset while DOS is busy. */
int plat_aux_irq(void)
{
    struct dos_aux_replay *q = aux_replay();
    struct wincbx *x;
    if (!aux_state || aux_rollback_pending || aux_refused) return 0;
    x = cbx();
    while (x->qtail != x->qhead) {
        unsigned tail = x->qtail;
        aux_reset_boundary(q->epoch[tail]);
        aux_at = aux_arrived(q->tsc[tail]);
        aux_input(x->q[tail]);
        x->qtail = (u8)((tail + 1) & (WIN_AUXQ - 1));
    }
    if (q->loss) {
        unsigned phase;
        aux_reset_boundary(q->loss_epoch);
        if (aux_relative) {
            phase = aux_rel_skip ? 3 - aux_rel_skip : aux_rel_count;
            phase = (phase + q->loss - 1) % 3;
            aux_rel_count = 0;
            aux_rel_skip = (u8)(phase ? 3 - phase : 0);
        } else {
            /* Loss is counted modulo three. Only a fresh enable gives
               the vendor stream a known boundary. */
            if (!aux_discard) {
                aux_discard = 1;
                ps2tp_input_lost();
                pointer_deliver(RDCH_POINTER_PAD, 0, 0, 0, 0, 0);
            }
        }
        q->loss = 0;
    }
    aux_reset_boundary(q->reset);
    return 1;
}

/* keyboard bytes that came while the touchpad was being programmed: back through the queue */
static void dos_kbd_sink(const u8 *b, int n)
{
    while (n-- > 0) kq_put(0xD2, *b++);
}

static int aux_quiesce(void)
{
    int n;

    /* A FocalTech pad gets the reset alone (record 0027 section 3.2). */
    if (!ps2tp_gate_open()) return 1;
    /* A reply-valued report byte can leave the real F5 ACK in flight. */
    aux_cmd(0xF5);
    for (n = 0; n < 32 && glue_read(4) >= 0; n++) ;
    return n < 32;
}

static int aux_reset(void)
{
    int tries;
    for (tries = 0; tries < 2; tries++) {
        int bat, id;
        if (!aux_quiesce() || aux_cmd(0xFF)) continue;
        bat = glue_read(1000);
        id = glue_read(30);
        if (bat == 0xAA && id == 0) return 0;
    }
    return KBC_FAILED;
}

static void dos_aux_sink(u8 b)
{
    struct dos_aux_replay *q = aux_replay();
    u8 next = (u8)(q->head + 1);

    kbk_taken();
    if (next != q->tail) {
        q->bytes[q->head] = b;
        q->head = next;
    }
}

/* The loader publishes the IRQ 12, INT 15h and VxD verdict. */
static int aux_live_route(void)
{
    return !(cb->flags & CBF_VXD) && (aux_replay()->routes == 1 || chain_forced);
}

/* Acquisition and recovery must also exclude a live INT 33h owner, which may
   drive the port itself. A client of the BIOS pointing device calls does not. */
static int aux_routes_clear(void)
{
    u32 mouse;
    if (!aux_live_route()) return 0;
    if (cb->flags & (CBF_AUXBIOS | CBF_PEER33)) return 1;
    mouse = DOS_VECTOR(0x33);
    return !mouse || DOS_VECTOR_OPCODE((mouse >> 16) * 16UL + (mouse & 0xFFFF)) == 0xCF;
}

static int aux_link_refused(void)
{
    return plat_link && plat_link->state == RDCH_LINK_REFUSED;
}

static void aux_retry(void)
{
    if (aux_refused || aux_unverified) return;
    aux_reacquire = 1;
    aux_retry_ms = plat_ms() + 1000;
}

static int aux_close_route(u8 target);

/* Outcomes beside the controller's: another owner holds a route, or the pad
   did not take its protocol on a controller that did respond. */
enum { AUX_RESET_FAILED = 1, AUX_ROUTE_BUSY = 2, AUX_PAD_FAILED = 3 };

static void stand_down_seen(void);

static int aux_begin_with_sink(u8 *ccb, void (*sink)(u8))
{
    int result;

    if (kbk_stood_down()) return KBC_FAILED;
    if (!aux_live_route()) return AUX_ROUTE_BUSY;
    /* A live pad's begin can retry a command-byte restore or keyboard reopen
       before starting its own transaction. */
    if (kbc_cleanup_owed() && !aux_routes_clear()) return AUX_ROUTE_BUSY;
    kbc_stray = sink;
    result = kbc_begin(ccb);
    if (result == KBC_CCB_AMBIGUOUS) result = kbc_begin(ccb);
    return result;
}

static int aux_begin(u8 *ccb)
{
    return aux_begin_with_sink(ccb, NULL);
}

static int aux_restore_setup(void)
{
    if (!aux_routes_clear()) return AUX_ROUTE_BUSY;
    if (aux_close_route(aux_restore_byte)) return KBC_CLOSE_FAILED;
    aux_restore_pending = 0;
    aux_left = 0;
    return 0;
}

/* The command byte to put back after a failed acquisition: on return from
   Windows the aux bits are the ones found before DOS took the route. While a
   client of the BIOS calls uses the route, it is left as it was found. */
static u8 aux_restore_target(u8 ccb)
{
    if (!aux_left || (cb->flags & CBF_AUXBIOS)) return ccb;
    return (u8)((ccb & ~CCB_AUX_MASK) | (aux_ccb & CCB_AUX_MASK));
}

/* kbk_open leaves IRQ 12 masked: its mask back as found, where the pad is not taken */
static void irq12_as_found(void)
{
    outb(0xA1, (u8)((inb(0xA1) & ~AUX_IRQ_MASK) | *irq12_found));
}

static int aux_admission_ready(void)
{
    u8 status = inb(0x64);
    return !(status & 0x02) && (status & 0x21) != 0x21;
}

static int rdch_client_free(void)
{
    return plat_link && plat_link->plat_version >= RDCH_MOD_CLIENT_FREE_VERSION &&
           (plat_link->plat_caps & RDCH_MOD_CLIENT_FREE_MASK) == RDCH_MOD_CLIENT_FREE_WORD;
}

static void aux_start(void)
{
    struct wincbx *x = cbx();
    u8 ccb;
    int result, found = 0;
    aux_reacquire = 0;
    if (chain_lost) return;
    if (!aux_state) cb->flags &= ~CBF_ENHPAD;
    if (!kbk_may_take() || aux_refused || aux_unverified || aux_link_refused() || aux_state || (cb->opts & OPT_NOKBC) ||
        (cb->opts2 & (OPT2_NOTP | OPT2_NOPS2))) return;
    if (cb->flags & CBF_NOPORT) {       /* what is still to be put back is not ours any more */
        aux_restore_pending = 0;
        /* IRQ 12's mask is as found since the handover (lap_entry), or a client's. Nothing
           here takes a pad any more. */
        chain_lost = 1;
        chain_fails = CHAIN_FAILS;
        return;
    }
    if (aux_restore_pending) {
        if (aux_restore_setup() || aux_replay_retry) aux_retry();
        return;
    }
    /* cb is the resident's block. The platform's AUX fields are reserved. */
    if ((rdch_client_free() &&
         (cb->flags & (CBF_AUXBIOS | CBF_WINSTD | CBF_MBOX | CBF_AUXWIN))) ||
        pad_release_pending || !aux_routes_clear() || aux_replay()->head != aux_replay()->tail) {
        aux_retry();
        return;
    }
    if ((cb->flags & CBF_AUXBIOS) && aux_probed && !aux_wastp) {
        irq12_as_found();
        return;
    }

    aux_replay_retry = 0;
    kbc_kbd_sink = dos_kbd_sink;
    kbc_stray = NULL;
    /* The command byte is the loader's (kbc_no_capture): it cannot show another
       owner's route, as kbc_begin_unclaimed reads it. A port whose output is pending
       is left alone; a refused transaction, a key on the wire among them, is asked
       for again later. */
    if (!aux_parked && !aux_left && !(cb->flags & CBF_AUXBIOS)) {
        struct dos_aux_replay *q = aux_replay();

        result = KBC_CCB_AMBIGUOUS;
        if (aux_admission_ready()) {
            q->mouse_vector = DOS_VECTOR(0x33);
            q->owner_flags = cb->flags & AUX_OWNER_FLAGS;
            result = aux_begin_with_sink(&ccb, dos_aux_sink);
            kbc_stray = NULL;
        }
    } else {
        result = aux_begin(&ccb);
    }
    if (result) {
        aux_retry();
        return;
    }
    if (aux_replay()->head != aux_replay()->tail) {
        aux_replay_retry = 1;
        aux_restore_byte = aux_restore_target(ccb);
        aux_restore_pending = 1;
        aux_restore_setup();
        aux_retry();
        return;
    }
    ps2tp_set_abs(plat_mouse_abs);
    if (ps2tp_prepare(&glue_io)) found = ps2tp_probe(&glue_io, plat_mouse);
    aux_probed = 1;
    aux_wastp = (u8)(found != 0);
    if (!found || !ps2tp_enable() || kbc_end_checked(ccb, 1)) {
        aux_restore_byte = aux_restore_target(ccb);
        /* The mouse works on for the BIOS, or for the driver of a route that
           is left open. A clock left on without the interrupt is the one case
           to leave it silent: its first byte would block the keyboard's. */
        if (ps2tp_restore(&glue_io)) {
            if ((cb->flags & CBF_AUXBIOS) || (found && (aux_restore_byte & CCB_AUX_MASK)))
                aux_cmd(0xF4);
            else
                kbk_pad_silent();
        }
        if (found) ps2tp_off();
        irq12_as_found();
        aux_restore_pending = 1;
        if (aux_restore_setup()) aux_retry();
        return;
    }

    /* Standard-mode parking leaves the active route open. Keep the
       original masks and aux bits for a later enhanced-mode handoff. */
    if (!aux_parked && !aux_left) {
        aux_ccb = ccb;
        aux_master_mask = inb(0x21) & CASCADE_MASK;
        aux_slave_mask = *irq12_found;
    }
    aux_parked = aux_left = 0;
    /* The callback queue may already hold ring output or a veto resync. */
    x->qhead = x->qtail = aux_replay()->loss = 0;
    aux_bioscnt = x->bioscnt;
    aux_epoch = aux_replay()->reset;
    aux_relative = aux_rel_count = aux_rel_skip = aux_discard = 0;
    pad_abs.seeded = 0;
    aux_dirty = 0;
    aux_check_ms = plat_ms();
    aux_good0 = ps2tp_stats(&aux_bad0);
    outb(0x21, (u8)(inb(0x21) & ~CASCADE_MASK));
    outb(0xA1, (u8)(inb(0xA1) & ~AUX_IRQ_MASK));
    aux_state = 1;
    x->mode = 1;
    if (enh_pad && ps2tp_enhanced()) cb->flags |= CBF_ENHPAD;
}

/* The handoff needs both the command-byte write and the keyboard close.
   A failed close stays owed to the controller transaction, which the next
   begin, the rollback and the cleanup owner retry. */
static int aux_close_route(u8 target)
{
    return kbc_close_route(target) ? KBC_CLOSE_FAILED : 0;
}

static int pointer_packet_room(void)
{
    struct wincbx *x = cbx();

    return pointer_route() != RDCH_POINTER_BIOS ||
           (!output_count && !m_dirty &&
            ((x->phead + 1) & (WIN_AUXPK - 1)) != x->ptail);
}

static void release_pad_output(void)
{
    /* A readiness check that flushes would republish the pre-veto hold. */
    if (pointer_level_changes(RDCH_POINTER_PAD, 0) &&
        (!pointer_packet_room() || !pointer_mailbox_ready())) return;
    pointer_deliver(RDCH_POINTER_PAD, 0, 0, 0, 0, 0);
    pad_release_pending = 0;
}

/* Keep the IRQ masks when the BIOS still needs to drain aux bytes. */
static void aux_release(enum aux_release_reason reason, int keep_masks)
{
    struct wincbx *x = cbx();
    x->mode = 0;
    if (!keep_masks && !(cb->flags & CBF_AUXBIOS)) {
        outb(0xA1, (u8)((inb(0xA1) & ~AUX_IRQ_MASK) | aux_slave_mask));
        outb(0x21, (u8)((inb(0x21) & ~CASCADE_MASK) | aux_master_mask));
    }
    ps2tp_off();
    aux_state = 0;
    aux_rollback_pending = aux_replay()->owes = 0;
    aux_dirty = 0;
    x->qhead = x->qtail = aux_replay()->loss = 0;
    if (reason != AUX_HANDOVER) {
        pad_release_pending = 1;
        release_pad_output();
    }
}

/* No controller cleanup is safe after losing the IRQ 12 chain. */
static void aux_abandon(int keep_keyboard, int defer_release)
{
#if PS2_FAM_VMMOUSE
    /* the next owner of the port meets a relative mouse */
    ps2tp_stop_abs();
#endif
    aux_reacquire = 0;
    cbx()->mode = 0;
    aux_restore_pending = aux_replay_retry = aux_left = 0;
    if (!keep_keyboard) {
        kq2_tail = kq2_head;
        cb->kq_tail = cb->kq_head;
    }
    aux_replay()->tail = aux_replay()->head;
    if (aux_state) {
        aux_release(defer_release ? AUX_HANDOVER : AUX_PARK, 1);
        if (defer_release) pad_release_pending = 1;
    }
}

static void aux_guard_route(int defer_release)
{
    /* The loader reports the outcome of the chain walk, including any KB
       edge through the platform. Only an unverifiable route is latched. */
    if (aux_unverified || aux_replay()->routes != AUX_ROUTE_UNVERIFIED) return;
    aux_unverified = 1;
    aux_abandon(1, defer_release);
    rdchring_log("RDCULAP: aux route unverified\n");
}

static void aux_handle_refusal(void)
{
    int owned = aux_state != 0;

    if (aux_refused || !aux_link_refused()) return;
    aux_refused = 1;
    aux_reacquire = 0;
    cbx()->mode = 0;
    aux_no_io = !(plat_link->refused_opts2 & (OPT2_NOPS2 | OPT2_NOTP));
    if (aux_no_io) {
        /* The late platform can already own the controller. Old cleanup
           and replay are unsafe even if pad acquisition only got partway. */
        aux_abandon(0, 0);
    }
    if (owned) rdchring_log("DOS ring: platform refused, releasing PS/2\n");
    else rdchring_log("DOS ring: platform refused\n");
}

static int aux_fallback(u8 ccb, enum aux_release_reason reason)
{
    int enable = reason == AUX_PARK || (cb->flags & CBF_AUXBIOS);
    u8 fallback = enable ? CCB_AUX_IRQ : aux_ccb & CCB_AUX_MASK;
    int reset = aux_reset(), silent = 0;
    if (reset || enable) silent = aux_cmd(0xF4);
    /* Verify keyboard reopen with the active aux route before restoring
       the original aux bits. A stalled final write has no DOS IRQ owner
       until rollback restores both the native protocol and the route. */
    if (aux_close_route((u8)((ccb & ~CCB_AUX_MASK) | CCB_AUX_IRQ)))
        return KBC_CLOSE_FAILED;
    if (reset) {
        if (reason == AUX_LIVE_FALLBACK) *kb_give_up = 1;
        return AUX_RESET_FAILED;
    }
    if (silent && reason == AUX_PARK) return AUX_PAD_FAILED;    /* a mouse that says nothing */
    if (fallback != CCB_AUX_IRQ) {
        u8 target = (u8)((ccb & ~(CCB_AUX_MASK | CCB_KBD_DISABLE)) | fallback);
        cbx()->mode = 0;
        if ((kbc_write(0x60, target) && kbc_write(0x60, target)) || kbc_wait_in())
            return KBC_CLOSE_FAILED;
    }
    aux_release(reason, reason == AUX_PARK);
    return 0;
}

static int aux_rollback(void)
{
    struct wincbx *x = cbx();
    u8 ccb;
    int programmed, enabled, closed, result;
    if (!kbk_may_take() || !aux_routes_clear()) return AUX_ROUTE_BUSY;
    result = aux_begin(&ccb);
    if (result) return result;
    programmed = ps2tp_active() ? ps2tp_reprogram(&glue_io) :
                                 (ps2tp_prepare(&glue_io) && ps2tp_probe(&glue_io, plat_mouse));
    enabled = programmed && ps2tp_enable();
    closed = !aux_close_route((u8)((ccb & ~CCB_AUX_MASK) | CCB_AUX_IRQ));
    if (!closed) return KBC_CLOSE_FAILED;
    if (!programmed || !enabled) return AUX_PAD_FAILED;
    x->qhead = x->qtail = aux_replay()->loss = 0;
    aux_epoch = aux_replay()->reset;
    aux_relative = aux_rel_count = aux_rel_skip = aux_discard = 0;
    aux_dirty = 0;
    aux_good0 = ps2tp_stats(&aux_bad0);
    aux_check_ms = plat_ms();
    aux_rollback_pending = aux_replay()->owes = 0;
    x->mode = 1;
    return 0;
}

static void aux_defer_rollback(void)
{
    cbx()->mode = 0;
    aux_rollback_pending = aux_replay()->owes = 1;
    aux_rollback();
}

static int aux_stop(enum aux_release_reason reason, int committed)
{
    u8 ccb;
    int result;
    if (!aux_state) return 0;
    if (!aux_live_route()) return AUX_ROUTE_BUSY;
    /* Only a dead controller or another owner keeps the rollback. Otherwise
       the hand-over below resets the pad and closes the route itself. */
    if (aux_rollback_pending) {
        if (aux_refused) {
            if (!aux_routes_clear()) return AUX_ROUTE_BUSY;
        } else {
            result = aux_rollback();
            if (result == KBC_CLOSE_FAILED || result == AUX_ROUTE_BUSY) return result;
        }
    }

    result = aux_begin(&ccb);
    if (!result) result = aux_fallback(ccb, reason);
    if (!committed && reason == AUX_HANDOVER && result == KBC_CLOSE_FAILED) aux_defer_rollback();
    return result;
}

static int aux_frame_pending(void)
{
    return aux_rel_count || aux_rel_skip;
}

void dos_aux_drop_frame(void)
{
    aux_rel_count = aux_rel_skip = 0;
}

/* A byte read from the controller directly, decoded as it arrives. */
static void aux_live_byte(u8 b)
{
    kbk_taken();
    aux_at = plat_ms();
    aux_input(b);
}

/* kbc_stray carries pending relative bytes until reporting is disabled,
   then carries absolute bytes as soon as the stream enable is acknowledged. */
static int aux_program_cmd(u8 cmd)
{
    int result;
    if (cmd == 0xF5 && aux_relative && kbc_stray)
        kbc_aux_frame_pending = aux_frame_pending;
    result = kbc_io.cmd(cmd);
    kbc_aux_frame_pending = NULL;

    if (result) return result;
    if (cmd == 0xF5) {
        kbc_stray = NULL;
    } else if (cmd == 0xF4 && aux_enabling) {
        if (aux_relative) ps2tp_carry_buttons(pointer_buttons[RDCH_POINTER_PAD]);
        aux_relative = aux_rel_count = aux_rel_skip = aux_discard = 0;
        kbc_stray = aux_live_byte;
    }
    return 0;
}

static int aux_program_read(u32 ms)
{
    return glue_read(ms);
}

static int aux_program_once(u8 cmd)
{
    return kbc_io.once(cmd);
}

static const struct ps2io aux_program_io = { aux_program_cmd, aux_program_read, aux_program_once };

/* Nonzero when the transaction could not start; the caller retries. */
/* aux_input as kbc.c's sink: the byte was read from the port just now */
static void aux_input_read(u8 b)
{
    kbk_taken();
    aux_input(b);
}

static int aux_reprogram(void)
{
    u8 ccb;
    int enabled, closed;
    int relative = aux_relative && !aux_discard;
    int begun;

    if (!kbk_may_take()) return AUX_ROUTE_BUSY;
    begun = aux_begin_with_sink(&ccb, relative ? aux_input_read : NULL);
    if (begun) {
        kbc_stray = NULL;
        return begun;
    }
    enabled = (relative || aux_quiesce()) && ps2tp_reprogram(&aux_program_io);
    if (enabled) {
        aux_enabling = 1;
        enabled = ps2tp_enable();
        aux_enabling = 0;
    }
    closed = enabled && !kbc_end_checked(ccb, 1);
    kbc_stray = NULL;
    if (!closed) {
        int result;
        pointer_deliver(RDCH_POINTER_PAD, 0, 0, 0, 0, 0);
        result = aux_fallback(ccb, AUX_LIVE_FALLBACK);
        if (result == KBC_CLOSE_FAILED) aux_defer_rollback();
        else if (result) {
            kbc_end(ccb, 1);
            aux_dirty = 1;
            aux_bios_ms = plat_ms();
        }
        return 0;
    }
    aux_good0 = ps2tp_stats(&aux_bad0);
    aux_check_ms = plat_ms();
    return 0;
}

static int aux_recover_bios(void)
{
    struct wincbx *x = cbx();
    u32 now;
    int screen;

    if (!aux_state || aux_no_io || aux_unverified || aux_refused ||
        aux_rollback_pending || x->bios) return 0;
    plat_aux_irq();
    now = plat_ms();
    if (x->bioscnt != aux_bioscnt) {
        struct dos_aux_replay *q = aux_replay();
        aux_bioscnt = x->bioscnt;
        aux_bios_ms = q->bios_tsc[1] ? aux_arrived(q->bios_tsc[0]) : now;
        aux_dirty = 1;
    }
    if (!aux_dirty && !aux_discard) return 0;
    if ((!aux_dirty || now - aux_bios_ms >= 150) && aux_live_route()) {
        screen = scr_on;
        scr_on = 0;
        aux_dirty = 0;
        if (aux_reprogram() && !aux_discard) aux_dirty = 1;
        scr_on = screen;
    }
    return 1;
}

/* A begin or close that could not reopen the keyboard or restore the
   command byte leaves that cleanup to the core, also when no pad was
   published and no new AUX admission is allowed. Once it completes, AUX
   admission is tried again as after any failed acquisition. */
static void kbc_cleanup(void)
{
    if (!kbk_may_take() || aux_state || aux_restore_pending || (cb->flags & CBF_NOPORT) || !kbc_cleanup_owed() ||
        !aux_routes_clear()) return;
    if (kbc_cleanup_wait && (s32)(plat_ms() - kbc_cleanup_ms) < 0) return;
    kbc_cleanup_wait = kbc_retry_rollback() != 0;
    if (kbc_cleanup_wait) kbc_cleanup_ms = plat_ms() + 1000;
    else aux_retry();
}

/* Windows in standard mode without a driver that reads the pad here: it has its own. */
static int std_unread(void)
{
    return (cb->flags & CBF_WINSTD) && !(cb->flags & (CBF_MBOX | CBF_AUXWIN | CBF_PEERWIN));
}

/* The way of IRQ 12 where another program has taken it. The pad may be asked only with its
   reports on: in its own protocol, or as the mouse of a client that has enabled it. Not proved: a plain mouse again, though the route is another's; the port is
   still this driver's. Nonzero: nothing else at this poll. */
static int aux_chain(void)
{
    struct dos_aux_replay *q = aux_replay();
    struct wincbx *x = cbx();
    u8 was = chain_was;
    /* No BIOS call has reset the pad since it was set up. */
    int own = aux_state && x->mode && !aux_rollback_pending && !aux_relative && q->reset == aux_epoch;
    int result;

    chain_was = q->chain;
    if (x->bioscnt != chain_bios) {
        chain_bios = x->bioscnt;
        chain_bios_ms = plat_ms();
    }
    if (q->chain == CHAIN_OK) {
        if (!chain_lost || chain_fails >= CHAIN_FAILS || std_unread()) return 0;
        chain_lost = 0;
        aux_start();
        return 1;
    }
    if (q->chain == CHAIN_NEW) {
        /* In Windows' standard mode a driver may read IRQ 12 without this vector. */
        if (cb->flags & CBF_WINSTD) return 0;
        if (!q->off && plat_ms() - chain_bios_ms >= 150 &&
            ((own && !aux_discard) || (aux_wastp && (cb->flags & CBF_AUXBIOS) && x->cbfn)))
            q->ask = 1;
        return 0;
    }
    if (q->chain != CHAIN_LOST) return 0;
    if (was != CHAIN_LOST && chain_fails < CHAIN_FAILS) chain_fails++;
    if (!aux_state) {
        chain_lost = 1;
        return 0;
    }
    if (own || aux_rollback_pending) {
        if (!kbk_may_take()) return 1;
        if (chain_wait && plat_ms() - chain_ms < chain_wait * 100UL) return 1;
        chain_forced = 1;
        result = aux_stop(AUX_PARK, 0);
        chain_forced = 0;
        /* Refused for a key on the wire: soon again, and no try of the three. */
        chain_wait = result == KBC_CCB_AMBIGUOUS ? 1 : result ? 10 : 0;
        chain_ms = plat_ms();
        if (result && (result == KBC_CCB_AMBIGUOUS || ++chain_tries < 3)) return 1;
        /* It stays in a protocol the other handler cannot read: the port goes off. */
        if (result) *kb_give_up = 1;
    }
    /* Else a program's BIOS calls have made it a mouse already. */
    if (aux_state) aux_release(AUX_PARK, 1);
    chain_wait = chain_tries = 0;
    chain_lost = aux_parked = 1;
    return 1;
}

/* after the pointing device BIOS calls have settled, and when only garbage comes (someone
   reset the pad behind our back) */
void plat_aux_poll(void)
{
    u32 now, n, bad;
    static u8 parked, stop_attempts, std_ms_valid, park_retry, refused_attempts;
    static u32 std_ms, park_retry_ms;
    if (aux_no_io || aux_unverified || cbx()->bios) return;
    kbc_cleanup();
    if (aux_refused) {
        int result;
        if (aux_restore_pending) aux_restore_setup();
        result = aux_stop(AUX_PARK, 0);
        if (result && result != AUX_ROUTE_BUSY && ++refused_attempts == 3)
            aux_release(AUX_PARK, 1);
        return;
    }
    if (aux_chain()) return;
    if (aux_rollback_pending) {
        aux_rollback();
        return;
    }
    /* Windows standard mode: its own PS/2 mouse driver (MOUSE.DRV) takes the aux port; the
       touchpad in our protocol would only give it garbage, and reprogramming the pad after
       each of its resets keeps the 8042 busy (keyboard and mouse stop). Unless WINMOUSE.DRV
       claims the pad within a few seconds, it goes back to its mouse mode until Windows
       ends. */
    if (std_unread()) {
        if (!std_ms_valid) {
            std_ms = plat_ms();
            std_ms_valid = 1;
        }
        if (parked) return;
        if (aux_state && plat_ms() - std_ms > 3000) {
            int result;
            /* As in the base: an ambiguous command byte is retried after a
               second and is not one of the three attempts. */
            if (park_retry && plat_ms() - park_retry_ms < 1000) return;
            result = aux_stop(AUX_PARK, 0);
            if (result == AUX_ROUTE_BUSY) return;
            park_retry = result == KBC_CCB_AMBIGUOUS;
            if (park_retry) {
                park_retry_ms = plat_ms();
                return;
            }
            if (!result || ++stop_attempts == 3) {
                if (aux_state) aux_release(AUX_PARK, 1);
                aux_parked = parked = 1;
            }
            return;
        }
    } else {
        std_ms_valid = 0;
        stop_attempts = 0;
        park_retry = 0;
    }
    if (parked) {
        parked = 0;
        aux_start();
    }
    if (!aux_state) return;
    if (aux_recover_bios()) return;
    now = plat_ms();
    if (now - aux_check_ms > 1000) {
        n = ps2tp_stats(&bad);
        if (n == aux_good0 && bad - aux_bad0 >= 12) {
            if (aux_reprogram() == KBC_CCB_AMBIGUOUS) {
                aux_dirty = 1;
                aux_bios_ms = now;
            }
            return;
        }
        aux_good0 = n;
        aux_bad0 = bad;
        aux_check_ms = now;
    }
}
int pointer_route(void)
{
    if (cb->flags & (CBF_MBOX | CBF_PEERWIN)) return RDCH_POINTER_MBOX;
    if ((cb->flags & CBF_AUXBIOS) && cbx()->cbfn) return RDCH_POINTER_BIOS;
    if (cb->flags & CBF_PEER) return RDCH_POINTER_MBOX;
    return 0;
}

static void mailbox_stamp(int force)
{
    if (++cb->mb_seq == 0 && force) ++cb->mb_seq;
    cb->mb_flags |= RDCH_MB_UNREAD;
}

static void mailbox_publish(int force)
{
    unsigned level, pressed;

    if (cb->mb_flags & RDCH_MB_UNREAD) return;
    if (!force && !(output_count || cb->mb_dx || cb->mb_dy || cb->mb_dz || (cb->mb_flags & 1)))
        return;
    if (output_count) {
        level = take_level();
        pressed = level & ~cb->mb_btn;
        cb->mb_btn = (u8)level;
        cb->mb_flags |= (u8)(((pressed & 7) << 4) | ((pressed & 0x18) >> 2));
    }
    mailbox_stamp(force);
}

static void ps2_flush(void)
{
    if (pointer_route() == RDCH_POINTER_MBOX) {
        if (!(cb->mb_flags & 1)) {
            cb->mb_dx = (s16)clamp((s32)cb->mb_dx + pad_motion.dx + ring_motion.dx, 32000);
            cb->mb_dy = (s16)clamp((s32)cb->mb_dy + pad_motion.dy + ring_motion.dy, 32000);
            pad_motion.dx = pad_motion.dy = ring_motion.dx = ring_motion.dy = 0;
        }
        cb->mb_dz = (s8)clamp((s32)cb->mb_dz + pad_motion.dz + ring_motion.dz, 127);
        pad_motion.dz = ring_motion.dz = 0;
        stage_level(cb->mb_btn);
        mailbox_publish(0);
        stage_level(cb->mb_btn);
    } else {
        aux_packets();
    }
}

int pointer_ready(void)
{
    ps2_flush();
    return pointer_packet_room();
}

int pointer_level_changes(unsigned slot, unsigned buttons)
{
    return pointer_level(slot, buttons) != m_buttons;
}

int pointer_mailbox_ready(void)
{
    if (pointer_route() != RDCH_POINTER_MBOX) return 1;
    return output_count < OUTPUT_LEVELS;
}

int pointer_absolute_ready(unsigned slot, unsigned buttons)
{
    if (output_count) return 0;
    if (!(cb->mb_flags & RDCH_MB_UNREAD)) return 1;
    return mail_absolute && (cb->mb_flags & 1) &&
           pointer_level(slot, buttons) == cb->mb_btn;
}

static void retire_mailbox(void)
{
    cb->mb_dx = cb->mb_dy = cb->mb_dz = 0;
    cb->mb_absx = cb->mb_absy = 0;
    cb->mb_flags = cb->mb_btn = 0;
    mail_absolute = 0;
}

/* The BIOS client stays registered under Windows' mouse driver and gets no more of the pad:
   a button it saw down is let go. */
static void release_client(void)
{
    struct wincbx *x = cbx();
    u8 *p = x->pk[x->phead];

    if (!(cb->flags & CBF_AUXBIOS) || !x->cbfn || !aux_replay()->delivered) return;
    p[0] = 0x08;
    p[1] = p[2] = p[3] = 0;
    x->phead = (u8)((x->phead + 1) & (WIN_AUXPK - 1));
}

static void pointer_sync_route(int veto)
{
    int route = pointer_route();
    u8 cbgen = aux_replay()->cbgen, mbgen = aux_replay()->mbgen;
    int callback_changed = cbgen != output_cbgen;
    int mailbox_changed = mbgen != output_mbgen;

    if (callback_changed || (output_route == RDCH_POINTER_BIOS && route != output_route)) {
        cbx()->ptail = cbx()->phead;
        m_last_buttons = 0;
        rdchring_reseed();
        if (!callback_changed) release_client();
    }
    /* Nor does the next reader begin with it: the next report says what is held. */
    if (output_route && route != output_route) {
        pointer_release_ring();
        pointer_buttons[RDCH_POINTER_PAD] = 0;
        m_buttons = level_from_pad = 0;
    }
    if (mailbox_changed || (output_route == RDCH_POINTER_MBOX && route != output_route))
        retire_mailbox();
    if (route != output_route || (route == RDCH_POINTER_BIOS && callback_changed) ||
        (route == RDCH_POINTER_MBOX && mailbox_changed)) {
        /* A replacement must never inherit a stopped pad's held level. */
        if (veto && !aux_state) {
            pointer_buttons[RDCH_POINTER_PAD] = 0;
            m_buttons = pointer_level(RDCH_POINTER_PAD, 0);
            level_from_pad = 0;
            pad_release_pending = 0;
        }
        output_first = output_count = 0;
        clear_motion(&pad_motion);
        clear_motion(&ring_motion);
        m_dirty = 0;
    }
    if (route == RDCH_POINTER_BIOS && route != output_route) m_last_buttons = 0;
    output_route = route;
    output_cbgen = cbgen;
    output_mbgen = mbgen;
    if (route == RDCH_POINTER_MBOX && mailbox_changed) {
        stage_level(cb->mb_btn);
        mailbox_publish(1);
    }
}

void pointer_absolute(unsigned x, unsigned y)
{
    cb->mb_absx = (u16)x;
    cb->mb_absy = (u16)y;
    cb->mb_flags |= 1;
    mail_absolute = 1;
}

void pointer_release_ring(void)
{
    unsigned i;

    for (i = 0; i < RDCH_POINTER_PAD; ++i) pointer_buttons[i] = 0;
    if (m_buttons != pointer_buttons[RDCH_POINTER_PAD]) level_from_pad = 0;
    m_buttons = pointer_buttons[RDCH_POINTER_PAD];
    clear_motion(&ring_motion);
    if (mail_absolute && (cb->mb_flags & RDCH_MB_UNREAD)) cb->mb_flags &= ~1;
    mail_absolute = 0;
    m_dirty = pad_motion.dx || pad_motion.dy || pad_motion.dz;
}

int pointer_begin_poll(void)
{
    pointer_sync_route(0);
    if (mail_after_exit) {
        /* The ring poll has already retired the pre-exit levels on RESET. */
        mail_after_exit = 0;
        if (output_route == RDCH_POINTER_MBOX) mailbox_publish(1);
    }
    ps2_flush();
    if (output_route == RDCH_POINTER_MBOX && !stage_level(cb->mb_btn)) return 0;
    if (pad_release_pending) release_pad_output();
    return !pad_release_pending;
}

void pointer_deliver(unsigned slot, int dx, int dy, int dz,
                     unsigned buttons, int accel)
{
    struct pointer_motion *motion = slot == RDCH_POINTER_PAD ? &pad_motion : &ring_motion;
    unsigned aggregate;

    pointer_sync_route(0);
    buttons &= 0x1F;
    pointer_buttons[slot] = (u8)buttons;
    aggregate = pointer_level(slot, buttons);
    if (aggregate != m_buttons) level_from_pad = slot == RDCH_POINTER_PAD;
    m_buttons = aggregate;
    if (accel) mouse_speed(&dx, &dy);
    /* A wheel motion types no keys here: the arrows are E0 codes, put into the keyboard's
       stream in two writes each, and a byte of the PC's keyboard between them would be
       read with the prefix (a right Ctrl left down). No keyboard byte is read here, so
       nothing can tell that the keyboard's own sequence is whole. */
    motion->dx += dx;
    motion->dy += dy;
    motion->dz += dz;
    if (pointer_route() == RDCH_POINTER_MBOX) {
        motion->dx = clamp(motion->dx, 32000);
        motion->dy = clamp(motion->dy, 32000);
    } else if (dx || dy || dz) {
        m_dirty = 1;
    }
    ps2_flush();
}

void plat_mouse(int dx, int dy, int dz, int dw, int buttons)
{
    (void)dw;
    /* An old gesture timer can fire while the stream is relative or its
       absolute generation has been discarded. */
    if (aux_state && !aux_relative && !aux_discard)
        pointer_deliver(RDCH_POINTER_PAD, dx, dy, dz, (unsigned)buttons, 1);
}

/* A touch screen on the aux port, 0 - 65535. The mailbox takes the position;
   the BIOS callback only knows motion, made from the change of position as
   rdchring.c does it. The newest position replaces an unread one: a button
   level staged behind it then finds the pointer already there. */
void plat_mouse_abs(int x, int y, int dz, int dw, int buttons)
{
    int dx = 0, dy = 0, nx, ny;

    (void)dw;
    if (!aux_state || aux_relative || aux_discard) return;
    if (pointer_route() == RDCH_POINTER_MBOX) {
        pad_abs.seeded = 0;
        pointer_sync_route(0);
        pointer_absolute((unsigned)x, (unsigned)y);
    } else {
        if (pad_abs.seeded) {
            nx = x - pad_abs.x + pad_abs.carry_x;
            ny = y - pad_abs.y + pad_abs.carry_y;
            dx = nx / 64;
            dy = ny / 64;
            pad_abs.carry_x = nx - dx * 64;
            pad_abs.carry_y = ny - dy * 64;
        } else {
            pad_abs.carry_x = pad_abs.carry_y = 0;
        }
        pad_abs.x = x;
        pad_abs.y = y;
        pad_abs.seeded = 1;
    }
    pointer_deliver(RDCH_POINTER_PAD, dx, dy, dz, (unsigned)buttons, 0);
}

static void dos_log_init(void)
{
    com_port = 0;
    if (cb->opts & OPT_COM1) {
        com_port = 0x3F8;
        outb(0x3FB, 0x80); outb(0x3F8, 1); outb(0x3F9, 0);   /* 115200 8N1 */
        outb(0x3FB, 0x03); outb(0x3FC, 0x03); outb(0x3FA, 0xC7);
    }
}

static void peer_lock_update(void)
{
    unsigned locks;

    if (!peer) return;
    /* BIOS data area 0040:0017, Scroll/Num/Caps in bits 4 through 6. */
    locks = (DOS_BIOS_LOCKS >> 4) & 7;
    if (peer->lock.source == RDCH_DOS_LOCK_SOURCE_BIOS && peer->lock.flags == locks) return;
    ++peer->lock.seq;
    peer->lock.flags = (u8)locks;
    peer->lock.source = RDCH_DOS_LOCK_SOURCE_BIOS;
    ++peer->lock.seq;
}

int rdch_peer_read_evidence(const volatile struct rdch_peer_evidence *from,
                            struct rdch_peer_evidence *to)
{
    unsigned i, count, size, seq;

    seq = from->seq;
    if (seq & 1) return 0;
    count = from->count;
    size = from->snapshot_size;
    if (count > RDCH_PEER_EVIDENCE_COUNT || size > RDCH_PEER_SNAPSHOT_MAX_SIZE) return 0;
    for (i = 0; i < count * RDCH_PEER_EVIDENCE_RECORD_SIZE; ++i)
        to->records[i / RDCH_PEER_EVIDENCE_RECORD_SIZE][i % RDCH_PEER_EVIDENCE_RECORD_SIZE] =
            from->records[i / RDCH_PEER_EVIDENCE_RECORD_SIZE][i % RDCH_PEER_EVIDENCE_RECORD_SIZE];
    for (i = 0; i < size; ++i) to->snapshot[i] = from->snapshot[i];
    if (from->seq != seq) return 0;
    to->seq = (u16)seq;
    to->count = (u16)count;
    to->snapshot_size = (u16)size;
    return 1;
}

/* Private entry points used by the RDCULAP.BIN header. */
static u32 ent_init_call(struct core_params *p)
{
    cb = (struct wincb *)p->cb_lin;
    plat_link = (const volatile struct rdch_plat_link *)p->reserved[0];
    if (p->options_lin) hostopt_parse((const char *)p->options_lin);
    ps2tp_noscroll = (u8)hostopt_has((const char *)p->options_lin, "NOSTICKSCROLL");
    /* RDCULAP.386 reads no options. */
    if (ps2tp_noscroll) cb->flags |= CBF_NOSTICK;
    enh_pad = (u8)!hostopt_has((const char *)p->options_lin, "NOENHTP");
    peer = (volatile struct rdch_peer_block *)p->reserved[1];
    rdch_peer_latest_evidence = NULL;
    if (peer) {
        unsigned i;
        ++peer->settings_seq;
        for (i = 0; i < 4; ++i) peer->settings[i] = (u8)(cb->opts >> (i * 8));
        peer->settings[4] = (u8)cb->opts2;
        peer->settings[5] = (u8)(cb->opts2 >> 8);
        ++peer->settings_seq;
        peer_lock_update();
    }
    /* p_bios_vector is followed by the loader's IRQ0 count and the controller's block */
    irq0_n = (volatile u32 *)((const u32 *)(p + 1))[2];
    kbk_core_init(((const u32 *)(p + 1))[3]);
    keys_init((volatile struct ky_state *)((const u32 *)(p + 1))[6],
              (volatile struct ky_block *)((const u32 *)(p + 1))[7],
              hostopt_has((const char *)p->options_lin, "I2CKBD"), (cb->opts & OPT_NOKBC) != 0, peer);
    irq12_found = (const volatile u8 *)((const u32 *)(p + 1))[4];
    kb_give_up = (volatile u8 *)((const u32 *)(p + 1))[5];
    if (rdcu_pit_init(irq0_n)) return 1;
    ms_base = bios_ticks() * 55UL;
    cb->tsc_khz = 0;
    scr_on = (cb->opts & OPT_SCREEN) != 0;
    dbg_level = (cb->opts & OPT_DEBUG) ? 2 : 1;
    pool_init(p->pool_lin, p->pool_phys, p->pool_size);
    dos_log_init();
    log_init();
    aux_guard_route(0);
    aux_start();
    lap_serial_init((volatile struct rdculap_ser *)((const u32 *)(p + 1))[8],
                    (const char *)p->options_lin, peer ? peer->settings : 0,
                    peer ? &peer->settings_seq : 0, com_port);
    return 0;
}

void rdchring_log(const char *message)
{
    int screen = scr_on;

    scr_on = 0;
    kprintf("%s", message);
    scr_on = screen;
}

/* Stood down: held buttons are let go, and nothing is left that would take the port again,
   a rollback owed among it. */
static void stand_down_seen(void)
{
    if (aux_state) {
        pad_release_pending = 1;
        cbx()->mode = 0;
        aux_state = 0;
    }
    /* With no room for it now, asked again at the next poll; what waits behind an unread
       level goes on until the reader has it. The other pads are not read any more either. */
    pointer_release_ring();
    ps2_flush();
    if (pad_release_pending) release_pad_output();
    aux_reacquire = 0;
    aux_rollback_pending = aux_replay()->owes = 0;
    aux_restore_pending = 0;
    aux_parked = aux_left = 0;
}

static u32 ent_poll_call(u32 arg)
{
    static u32 next_poll;
    if (arg == POLL_RING_BASELINE) return !rdchring_baseline(plat_link);
    keys_poll();
    peer_lock_update();
    if (kbk_stood_down()) {
        stand_down_seen();
        kq_move();
        rdchring_keys(plat_link);       /* the pad's end is not the keyboard's */
        return 0;
    }
    if (peer && (peer->evidence.seq || rdch_peer_latest_evidence) &&
        (!rdch_peer_latest_evidence ||
         rdch_peer_latest_evidence->seq != peer->evidence.seq)) {
        struct rdch_peer_evidence *next =
            &peer_evidence[rdch_peer_latest_evidence == &peer_evidence[0]];
        if (rdch_peer_read_evidence(&peer->evidence, next)) rdch_peer_latest_evidence = next;
    }
    aux_guard_route(0);
    if (!aux_refused && aux_link_refused()) next_poll = plat_ms();
    aux_handle_refusal();
    kq_move();
    rdchring_poll(plat_link);
    lap_serial_poll();
    if (aux_refused && (s32)(plat_ms() - next_poll) >= 0) plat_aux_poll();
    if (aux_reacquire &&
        (!(cb->flags & CBF_WINSTD) || (cb->flags & (CBF_MBOX | CBF_AUXWIN | CBF_PEERWIN))) &&
        (s32)(plat_ms() - aux_retry_ms) >= 0 &&
        (aux_restore_pending ||
         (cb->kq_head == cb->kq_tail && cbx()->phead == cbx()->ptail))) {
        aux_start();
    }
    if ((s32)(plat_ms() - next_poll) >= 0) {
        if (cbx()->mode) {
            /* Decode what already arrived before the parser's timeouts run. */
            plat_aux_irq();
            if (!aux_relative && !aux_discard && aux_epoch == aux_replay()->reset) ps2tp_tick();
            ptp_tick();
        }
        if (!aux_refused) plat_aux_poll();
        if (cbx()->mode) ps2_flush();
        cb->pollcnt++;
        next_poll = plat_ms() + 40;
    }
    /* After a program's BIOS pointing calls the pad is set up again. Every poll asks: with
       no idle call every poll is a timer tick, 40 ms or more after the last. */
    aux_recover_bios();
    kq_move();
    return 0;
}

static u32 ent_irq_call(u32 irq)
{
    cb->irqcnt++;
    return irq == 12 && plat_aux_irq() ? 2 : 0;
}

static void park_aux_for_handover(int defer_release)
{
    /* A foreign hook may leave the pad in its vendor protocol. Preserve
       the prior claim for acquisition once DOS has a clear route again. */
    u8 left = aux_left || aux_state;
    aux_abandon(1, defer_release);
    aux_left = left;
    aux_retry();
}

static void shutdown_commit(int neutral)
{
    /* Replay a neutral level from the actual consumer state, without
       sending staged motion or button presses across the mode change. */
    output_first = output_count = 0;
    clear_motion(&pad_motion);
    clear_motion(&ring_motion);
    m_dirty = m_buttons = 0;
    if (pointer_route() == RDCH_POINTER_BIOS) {
        cbx()->phead = cbx()->ptail;
        m_last_buttons = aux_replay()->delivered;
        ps2_flush();
    } else if (pointer_route() == RDCH_POINTER_MBOX && (neutral || cb->mb_btn)) {
        /* Keep this publication across the standard-mode mailbox reset. */
        if (neutral) output_mbgen = aux_replay()->mbgen;
        retire_mailbox();
        mailbox_stamp(1);
    }
}

static int shutdown_controller(int committed)
{
    if (cb->flags & CBF_NOPORT) return 0;
    if (aux_restore_pending) {
        int restored = aux_restore_setup();
        if (restored) return restored == AUX_ROUTE_BUSY ? 2 : 1;
    }
    /* No hand-back with the keyboard closed or the command byte owed. */
    if (!aux_no_io && !aux_unverified && !aux_state && kbc_cleanup_owed()) {
        if (!aux_routes_clear()) return 2;
        if (kbc_retry_rollback()) return 1;
        kbc_cleanup_wait = 0;
    }
    if (aux_state) {
        int stopped = aux_stop(AUX_HANDOVER, committed);
        /* A failed close whose rollback completed at once left DOS in full
           ownership on a controller that answered: try the hand-over again. */
        if (!committed && stopped == KBC_CLOSE_FAILED && aux_state && !aux_rollback_pending)
            stopped = aux_stop(AUX_HANDOVER, committed);
        if (stopped == AUX_ROUTE_BUSY) return 2;
        if (stopped && (committed || stopped == KBC_CLOSE_FAILED || kbc_wait_in())) return 1;
        if (aux_state) aux_release(AUX_HANDOVER, 1);
        aux_left = 1;
        aux_reacquire = !aux_refused;
        aux_retry_ms = plat_ms();
    } else if (aux_left && !(cb->flags & CBF_AUXBIOS) && aux_routes_clear()) {
        /* A return that could not reacquire the route: put back the aux
           bits found before DOS before the next hand-over, unless a client
           of the BIOS calls uses the route. */
        u8 ccb;
        if (!aux_begin(&ccb)) {
            if (aux_close_route((u8)((ccb & ~CCB_AUX_MASK) | (aux_ccb & CCB_AUX_MASK))))
                return 1;
            aux_left = 0;
        } else if (committed) {
            return 1;
        }
    }
    return 0;
}

/* 0 hands over, 1 refuses for a controller that does not respond (the
   loader shows the controller notice), 2 refuses silently while another
   owner holds a route, and 3 refuses silently while output drains. */
static u32 ent_shutdown_call(u32 how)
{
    int ring_only = (how & SHUTDOWN_RING_ONLY) != 0;
    int start = !how || ring_only;
    int abandon;

    if (kbk_stood_down()) stand_down_seen();
    /* Windows' enhanced mode is about to start: the loader lets these go before it does. */
    if (how != SHUTDOWN_RESTART && how != SHUTDOWN_NEUTRAL) keys_leave();

    if (how == SHUTDOWN_RESTART) {
        u8 ccb;
        int tries;

        /* The pad reset is the pad in mouse mode, reporting off, as the BIOS left it. A key
           byte on the wire refuses a transaction: it is asked again, the waits letting IRQ 1
           take the byte. */
        if (!aux_state) return 0;
        for (tries = 0; aux_begin(&ccb); tries++) {
            if (tries == 5) return 0;
            plat_udelay(10000);
        }
        aux_reset();
        aux_close_route((u8)((ccb & ~CCB_AUX_MASK) | CCB_AUX_IRQ));
        /* If the PC does not restart after all, the pad is taken again. */
        aux_release(AUX_PARK, 1);
        aux_left = 1;
        aux_retry();
        return 0;
    }

    if (how == SHUTDOWN_NEUTRAL) {
        pointer_buttons[RDCH_POINTER_PAD] = 0;
        pointer_release_ring();
        rdchring_reseed();
        shutdown_commit(1);
        return 0;
    }
    if (how & SHUTDOWN_COMMIT) {
        int stopped = 0;

        aux_guard_route(1);
        if (!ring_only && !aux_unverified) stopped = shutdown_controller(1);
        if (stopped)
            rdchring_log("RDCULAP: the PS/2 device did not stop cleanly when Windows started\n");
        if (ring_only || aux_unverified || stopped) park_aux_for_handover(1);
        pointer_paused = 1;
        rdchring_shutdown();
        lap_serial_release();
        shutdown_commit(0);
        return 0;
    }
    if ((how & SHUTDOWN_PREPARE) || (start && rdch_client_free())) {
        /* An accepting chain makes this the last chance to refuse. A
           status read can detect a busy controller without taking a byte
           from its output buffer or disturbing the decoder. */
        if (ring_only || aux_unverified) return 0;
        if (aux_state || aux_restore_pending ||
            (!aux_no_io && kbc_cleanup_owed())) {
            if (!aux_live_route() ||
                ((aux_restore_pending || aux_rollback_pending || !aux_state) &&
                 !aux_routes_clear())) return 2;
            if (kbc_wait_in()) return 1;
        }
        return 0;
    }
    aux_guard_route(0);
    aux_handle_refusal();
    abandon = aux_unverified || ring_only;
    if (ring_only) park_aux_for_handover(0);
    if (start) pointer_sync_route(0);
    if (start && pointer_route() == RDCH_POINTER_BIOS) {
        if (abandon && pad_release_pending) {
            /* A real-mode drain can make room for the abandoned pad's release. */
            ps2_flush();
            release_pad_output();
        }
        if (!pointer_ready() && (output_count || m_buttons || m_last_buttons ||
                                 (abandon && (m_dirty || pad_release_pending))))
            return 3;
    }
    if (!how) {
        int result = shutdown_controller(0);
        if (result) return result;
    }
    if (start) {
        if (pointer_route() == RDCH_POINTER_BIOS && (m_buttons || m_last_buttons)) {
            unsigned held = m_buttons;
            m_buttons = 0;
            ps2_flush();
            m_buttons = held;
        }
        /* Keep the mailbox publication available if the lower chain vetoes. */
        paused_mail.dx = cb->mb_dx;
        paused_mail.dy = cb->mb_dy;
        paused_mail.dz = cb->mb_dz;
        paused_mail.buttons = cb->mb_btn;
        paused_mail.flags = cb->mb_flags;
        cb->mb_dx = cb->mb_dy = cb->mb_dz = 0;
        cb->mb_flags = cb->mb_btn = 0;
        pointer_paused = 1;
        rdchring_shutdown();
        lap_serial_release();
    }
    if (!ring_only) kq_move();
    return 0;
}

static u32 ent_resume_call(u32 arg)
{
    int veto = arg & 1, client_free = rdch_client_free();

    if (kbk_stood_down()) stand_down_seen();

    if (arg & RESUME_APM) {
        /* The loader has made the controller's transaction: the pad is let go, its IRQ masks
           kept as found before DOS, and set up again. */
        if (aux_state) {
            aux_release(AUX_PARK, 1);
            aux_left = 1;
        }
        aux_start();
        if (aux_state) return 0;
        aux_retry();            /* the polls go on trying after the loader has given up */
        return 1;
    }
    aux_guard_route(veto && client_free);
    if (pointer_paused && veto && !client_free) {
        int same_mailbox = aux_replay()->mbgen == output_mbgen;

        if (same_mailbox) {
            cb->mb_dx = paused_mail.dx;
            cb->mb_dy = paused_mail.dy;
            cb->mb_dz = paused_mail.dz;
            cb->mb_btn = paused_mail.buttons;
            cb->mb_flags = paused_mail.flags;
        }
        pointer_sync_route(1);
        if (!aux_state && pointer_buttons[RDCH_POINTER_PAD]) {
            pad_release_pending = 1;
            release_pad_output();
        }
        if (pointer_route() == RDCH_POINTER_MBOX) {
            stage_level(cb->mb_btn);
            if (same_mailbox && (paused_mail.flags & RDCH_MB_UNREAD)) {
                /* Timer08 may have read the cleared publication during the pause. */
                mailbox_stamp(1);
            } else {
                mailbox_publish(1);
            }
        }
        ps2_flush();
    } else if (pointer_paused && !veto) {
        /* Windows may have changed the controller during a ring-only hand-over. */
        kbc_retire_transaction();
        kbc_cleanup_wait = 0;
        /* Windows retired the old consumer. The writer RESET retires ring levels. */
        pointer_buttons[RDCH_POINTER_PAD] = 0;
        m_buttons = pointer_level(RDCH_POINTER_PAD, 0);
        level_from_pad = 0;
        clear_motion(&pad_motion);
        clear_motion(&ring_motion);
        pad_release_pending = 0;
        output_first = output_count = 0;
        retire_mailbox();
        mail_after_exit = 1;
        m_dirty = 0;
        output_route = m_last_buttons = 0;
        cbx()->ptail = cbx()->phead;
    }
    pointer_paused = 0;
    if (!(arg & 1)) kq2_tail = kq2_head;
    rdchring_resume();
    lap_serial_again();
    if ((arg & 2) || !aux_routes_clear()) {
        aux_retry();
        return 1;
    }
    if ((arg & 1) && !aux_no_io && !aux_unverified) {
        /* A veto leaves DOS responsible for cleanup even without a pad. */
        kbc_cleanup();
        if (kbc_cleanup_owed()) return 1;
    }
    aux_start();
    return 0;
}

/* The entries of the RDCULAP.BIN header: the clock reads channel 0 as a call begins and
   as it ends (src/dos/rdcupit.c). */
u32 __cdecl ent_init(struct core_params *p)
{
    u32 r = ent_init_call(p);

    rdcu_pit_leave();
    return r;
}

u32 __cdecl ent_poll(u32 arg)
{
    u32 r;

    rdcu_pit_enter();
    seg_ms = rdcu_pit_ms();
    r = ent_poll_call(arg);
    rdcu_pit_leave();
    return r;
}

u32 __cdecl ent_irq(u32 irq)
{
    u32 r;

    rdcu_pit_enter();
    seg_ms = rdcu_pit_ms();
    r = ent_irq_call(irq);
    rdcu_pit_leave();
    return r;
}

u32 __cdecl ent_shutdown(u32 how)
{
    u32 r;

    rdcu_pit_enter();
    seg_ms = rdcu_pit_ms();
    r = ent_shutdown_call(how);
    rdcu_pit_leave();
    return r;
}

u32 __cdecl ent_resume(u32 arg)
{
    u32 r;

    rdcu_pit_enter();
    seg_ms = rdcu_pit_ms();
    r = ent_resume_call(arg);
    rdcu_pit_leave();
    return r;
}
