/* rdcukq.c - RDCUCORE.BIN: the bytes of a USB keyboard on their way to the
   keyboard controller, and the lock keys' state.

   Adapted from WINUSB 1.2's src/dos/platdos.c (its kq2 queue, kq_hw_space,
   kq_move, kq_space, kq_put, kq_drain, plat_key and plat_kbd_leds), at
   https://github.com/ages2001/WINUSB, commit
   931b07fed072d1234be0c9c70c0760d43a746722, which carries no notice of its
   own; held to it by scripts/arrival/dos-ranges.json (design record 0003,
   sections 2 and 3). Each byte goes with the controller's command D2h (write
   the keyboard's output buffer) into the shell's queue of WIN_KQLEN entries
   (rdcures.inc, kq_head), which the shell drains in real mode from its INT 09h
   hook, after each poll and after each device request (rdcudos.asm, kq_drain);
   more wait here and move up as the shell drains. Where the two together are
   full a key event is dropped whole; room is kept for releases (KQ_RESERVE,
   design record 0003, section 6.7), so that a key the BIOS saw pressed is
   seen released, and the mouse's bytes and the wheel's keys leave it free as
   a press does (section 6.8). */
#include "rdcucpu.h"
#include "rdcutest.h"
#include "rdcukey.h"
#include "rdcuspd.h"
#include "rdcuptr.h"

#define WIN_KQLEN       20              /* the shell's KQLEN (rdcures.inc) */
#define C2QLEN          8               /* the shell's C2QLEN (rdcuc2.inc) */
struct rdcu_kq {                        /* the shell's kq_head, kq_tail, kq */
    volatile u8 kq_head;
    volatile u8 kq_tail;
    volatile u16 kq[WIN_KQLEN];         /* low byte the data, high byte the command */
    /* the mouse (record 0003, section 6): the shell's mq_flags to mb_absy, WINUSB's names */
    volatile u16 flags;                 /* CBF_ */
    volatile u16 wheel_ctl;             /* bit 0: an INT 33h client reads the wheel itself */
    volatile short mb_dx;               /* the mailbox the shell's INT 33h provider reads */
    volatile short mb_dy;
    volatile signed char mb_dz;         /* wheel, positive = away from the user */
    volatile u8 mb_btn;                 /* bit 0 left, 1 right, 2 middle, 3 fourth, 4 fifth */
    volatile u8 mb_seq;
    volatile u8 mb_flags;
    volatile u16 mb_absx;               /* a tablet's position, 0..65535 */
    volatile u16 mb_absy;
    /* record 0003, section 6.6: the shell's c2_head, c2_tail and c2q (rdcuc2.inc) */
    volatile u8 c2_head;
    volatile u8 c2_tail;
    volatile u8 c2q[C2QLEN][4];         /* the status, X, Y, unused */
    volatile u8 c2_btn;                 /* section 6.8: the buttons now, a packet's bits 0 to 2, for C206h */
    /* section 3.2: the shell's tm_seq, tm_bl, tm_bh (rdcuc2.inc), the last INT 16h AX=0305h */
    volatile u8 tm_seq;                 /* counted at each such call, written after the two below */
    volatile u8 tm_bl;                  /* the rate */
    volatile u8 tm_bh;                  /* the delay */
    /* record 0006, section 3, change M7: the shell's ps2_btn (rdcuc2.inc), the buttons of a PS/2
       mouse the shell reads through the BIOS for the Windows mouse driver, beside the USB ones */
    volatile u8 ps2_btn;
    /* change M9: the shell's kbc_hold, counted while it makes the BIOS's pointing device calls */
    volatile u8 kbc_hold;
    volatile u8 kq_e0;                  /* the shell's: E0h while a pair is open (kq_drain) */
};
#define CBF_WHEEL4      0x0100          /* WINUSB's flags (inc/winapi.h 70-73), the shell's equates */
#define CBF_AUXWIN      0x0400
#define CBF_AUXBIOS     0x0800          /* the BIOS's pointing device enabled: a DOS mouse driver reads the packets */
#define CBF_MBOX        0x1000          /* the shell's INT 33h provider was reset: it reads the mailbox */
#define CBF_C2H         0x8000          /* not WINUSB's: the shell keeps a handler of INT 15h C207h (section 6.6) */
#define CBF_WINMBOX     0x2000          /* not WINUSB's: the Windows 3.x mouse driver reads the mailbox, which alone
                                           takes a USB mouse's motion (record 0006, section 3, change M6) */
static struct rdcu_kq *cb;
struct rdcu_kq_stats rdcu_kqst;
#define KQ_RESERVE      32              /* record 0003, section 6.7: bytes a press leaves free for releases */
static volatile struct rdcu_ptr_res *ptr;
static void ps2_flush(void);
static void compat_pending(void);
static void side_send(void);
static void kb_repay(void);

#define KQ2LEN 257      /* one over 256: the shell's block keeps one entry more free */
static u16 kq2[KQ2LEN];
static u16 kq2_head, kq2_tail;

/* record 0003, section 6.11: of a USB keyboard's Alt, Left and Right keys those held, two
   bits each, without E0h and with it, as DOS was given them; and the back and forward
   clicks not yet typed, the oldest in bit 0, a bit set for forward */
static u8 kb_held;
static u8 kb_owed;      /* of those held, the ones whose release the full queue refused */
static u32 side_q;
static u8 side_n;
#ifndef RDCU_BIOS_KBFLAGS
#define RDCU_BIOS_KBFLAGS (*(volatile u8 *)0x417)      /* bit 3: Alt down, any keyboard */
#endif
#ifndef RDCU_BIOS_KBFLAGS3
#define RDCU_BIOS_KBFLAGS3 (*(volatile u8 *)0x496)     /* bit 1: an E0h is held for the next byte */
#endif

#ifndef RDCU_BIOS_WORD
#define RDCU_BIOS_WORD(off) (*(volatile u16 *)(0x400 + (off)))
#endif

static int kq_hw_space(void)
{
    int used = (cb->kq_head - cb->kq_tail + WIN_KQLEN) % WIN_KQLEN;
    /* one entry more is left free: the drain may take the tail back over an E0h */
    return WIN_KQLEN - 2 - used;
}

static void kq_move(void)
{
    while (kq2_tail != kq2_head && kq_hw_space() > 0) {
        cb->kq[cb->kq_head] = kq2[kq2_tail];
        cb->kq_head = (u8)((cb->kq_head + 1) % WIN_KQLEN);
        kq2_tail = (u16)((kq2_tail + 1) % KQ2LEN);
    }
}

static int kq_space(void)
{
    int hw = kq_hw_space();

    if (hw < 0) hw = 0;         /* the tail taken back over an E0h */
    return KQ2LEN - 1 - (int)((kq2_head - kq2_tail + KQ2LEN) % KQ2LEN) + hw;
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

/* Design record 0003, section 6.10 (not WINUSB's): an auxiliary byte the PC is about to read
   is not one nobody reads. The interrupts are off in every call into the image, so a byte of
   a PS/2 mouse or touchpad waits here while IRQ 12 is requested, or its handler, interrupted,
   is in service; the second 8259's registers show it (8259A data sheet, OCW3). Left reading
   the request register, as the BIOS leaves it. */
static int aux_owed(void)
{
    u8 v;
    if ((inb(0x21) & 0x04) || (inb(0xA1) & 0x10)) return 0;     /* the cascade or IRQ 12 masked */
    outb(0xA0, 0x0B);
    v = inb(0xA0);
    outb(0xA0, 0x0A);
    v |= inb(0xA0);
    return (v & 0x10) != 0;
}
static u32 aux_since;                   /* when the byte was first seen waiting */
static u8 aux_timed;                    /* aux_since holds a time */
static u8 aux_tail;                     /* the queue's tail then */

static int peer_owns_aux(void)
{
    return ptr && ptr->aux_committed;
}

/* a byte of the keyboard waits while the BIOS holds an E0h of ours: the prefix is taken back
   and the E0h goes again after that byte (st: the controller's status) */
static u32 prefix_since, prefix_seen;
static u8 prefix_timed;

static void kq_prefix_back(u8 st)
{
    if ((st & 0x21) != 0x01 || cb->kq_e0 != 0xE0 || !(RDCU_BIOS_KBFLAGS3 & 0x02)) return;
    RDCU_BIOS_KBFLAGS3 &= (u8)~0x02;
    cb->kq_e0++;
    cb->kq_tail = (u8)((cb->kq_tail + WIN_KQLEN - 1) % WIN_KQLEN);
}

/* push one queued byte into the controller if its output buffer is free */
static void kq_drain(void)
{
    u16 e;
    int i;
    u8 st;
    int peer_aux;
    u16 ent;
    if (rdcu_opts & OPT_NOKBC) return;
    kq_move();
    /* the half second below is one prefix's: it ends once that prefix is seen gone */
    if (cb->kq_e0 == 0xE0 || !(RDCU_BIOS_KBFLAGS3 & 0x02)) prefix_timed = 0;
    if (cb->kq_head == cb->kq_tail) kq_prefix_back(inb(0x64));
    if (cb->kq_head == cb->kq_tail) {
        aux_timed = 0;
        return;
    }
    if (cb->kbc_hold) kq_prefix_back(inb(0x64));
    if (cb->kbc_hold) {                 /* record 0006, M9: the BIOS talks to the pointing device */
        aux_timed = 0;
        return;
    }
    /* Record 0049, section 5.1: retire stale AUX entries in queue order,
       as the shell does. The peer alone reads its pending AUX data. */
    peer_aux = peer_owns_aux();
    ent = cb->kq[cb->kq_tail];
    if (peer_aux && (ent >> 8) == 0xD3) {
        aux_timed = 0;
        goto advance;
    }
    st = inb(0x64);
    if ((st & 0x21) == 0x21) {
        if (peer_aux) {
            aux_timed = 0;
            return;
        }
        /* mouse data nobody reads (aux interrupt off) would block the keyboard forever */
        if (!aux_timed || aux_tail != cb->kq_tail || aux_owed()) {
            aux_since = rdcu_ms();
            aux_timed = 1;
            aux_tail = cb->kq_tail;
        } else if (rdcu_ms() - aux_since > 300) {
            (void)inb(0x60);
            aux_timed = 0;
        }
        return;
    }
    aux_timed = 0;
    if (st & 0x03) {
        kq_prefix_back(st);
        return;
    }
    /* no byte of ours goes while an E0h of the PC's own is held; after the wait above for
       an auxiliary byte nobody reads, which must not stop for it */
    if (cb->kq_e0 != 0xE0 && (RDCU_BIOS_KBFLAGS3 & 0x02)) {
        /* A prefix whose second byte never reaches the BIOS would hold every byte of ours
           for good: after half a second it is dropped. The time counts while the drain keeps
           seeing it: after a longer gap the prefix seen can be a new one. */
        u32 now = rdcu_ms();

        if (!prefix_timed || now - prefix_seen > 400) {
            prefix_timed = 1;
            prefix_since = now;
        } else if (now - prefix_since > 500) {
            RDCU_BIOS_KBFLAGS3 &= (u8)~0x02;
        }
        prefix_seen = now;
        return;
    }
    /* the status once more, next to the command: a byte that came during the looks above
       would be written over on a controller that holds one byte */
    st = inb(0x64);
    if (st & 0x03) {
        kq_prefix_back(st);
        return;
    }
    e = cb->kq[cb->kq_tail];            /* taken beside its write, as scripts/check-kbc.py requires */
    outb(0x64, (u8)(e >> 8));
    for (i = 0; i < 10000 && (inb(0x64) & 0x02); i++) ;
    /* A data write now could reach the device as a command. Retry the entry. */
    if (i == 10000) return;
    outb(0x60, (u8)e);
advance:
    cb->kq_tail = (u8)((cb->kq_tail + 1) % WIN_KQLEN);
    if ((ent >> 8) == 0xD2) cb->kq_e0 = (u8)ent;
}

/* a key event of one or two bytes, as rdcukey.c gives them; the sequences this file makes
   are longer and are not looked at */
static void kb_note(const u8 *sc, int n, int taken)
{
    u8 code, bit;

    if (n > 2) return;
    code = (u8)(sc[n - 1] & 0x7F);
    if (code == 0x38) bit = 0x01;
    else if (code == 0x4B) bit = 0x04;
    else if (code == 0x4D) bit = 0x10;
    else return;
    if (n == 2) bit <<= 1;                              /* after E0h */
    if (taken) {
        kb_owed &= (u8)~bit;
        if (sc[n - 1] & 0x80) kb_held &= (u8)~bit;
        else kb_held |= bit;
    } else if (sc[n - 1] & 0x80) {
        kb_owed |= (u8)(kb_held & bit);
    }
}

/* the releases owed, given as room comes: DOS would keep the key down */
static void kb_repay(void)
{
    static const u8 code[3] = { 0xB8, 0xCB, 0xCD };     /* Alt, Left, Right */
    u8 b[2];
    int i, n;

    for (i = 0; i < 6; i++) {
        if (!(kb_owed & (1 << i))) continue;
        n = 0;
        if (i & 1) b[n++] = 0xE0;
        b[n++] = code[i >> 1];
        if (kq_space() < n) return;
        plat_key(b, n);
    }
}

void plat_key(const u8 *sc, int n)
{
    if (cb == NULL || (rdcu_opts & OPT_NOKBC)) return;
    if (kq_space() < n + ((sc[n - 1] & 0x80) ? 0 : KQ_RESERVE)) {
        kb_note(sc, n, 0);
        rdcu_log("dos: key queue full\n");
        rdcu_kqst.full++;
        return;
    }
    kb_note(sc, n, 1);
    rdcu_kqst.bytes += (u32)n;
    while (n--) kq_put(0xD2, *sc++);
    {
        u32 held = (u32)((kq2_head - kq2_tail + KQ2LEN) % KQ2LEN) + (u32)((cb->kq_head - cb->kq_tail + WIN_KQLEN) % WIN_KQLEN);
        if (held > rdcu_kqst.peak) rdcu_kqst.peak = held;
    }
    kq_drain();
}

/* the queue's block in the shell, by its linear address (rdcu_params, kq_lin) */
void rdcu_kq_init(u32 lin)
{
    cb = (struct rdcu_kq *)lin;
    kb_held = kb_owed = side_n = 0;
    side_q = 0;
}

/* each timer call: what waits here moved up, and a byte to the controller if
   it is free */
void rdcu_kq_poll(void)
{
    if (cb == NULL) return;
    if (kb_owed) kb_repay();
    if (side_n) side_send();
    if (ptr) ps2_flush();
    else compat_pending();
    kq_drain();
}

/* The keys the BIOS's buffer (0040:001A head, :001C tail, :0080 and :0082 its bounds) can still
   take, less what is on its way there; *read: where the next key is taken from, so that a
   program that reads is seen by its moving. A handler of INT 09h that keeps the keys itself
   leaves the buffer empty (record 0003, change 8) */
u32 rdcu_kq_room(u32 *read)
{
    u32 head = RDCU_BIOS_WORD(0x1A), tail = RDCU_BIOS_WORD(0x1C), from = RDCU_BIOS_WORD(0x80), to = RDCU_BIOS_WORD(0x82), size, held;
    *read = head;
    if (from >= to || ((from | to) & 1)) from = 0x1E, to = 0x3E;     /* a BIOS that keeps no bounds */
    size = (to - from) / 2;
    if (head < from || head >= to || tail < from || tail >= to) return 0;
    held = (tail + (to - from) - head) % (to - from) / 2;
    if (cb != NULL)
        held += (u32)((kq2_head - kq2_tail + KQ2LEN) % KQ2LEN) + (u32)((cb->kq_head - cb->kq_tail + WIN_KQLEN) % WIN_KQLEN);
    return held >= size - 1 ? 0 : size - 1 - held;
}

/* the shell's mouse flags (CBF_), for the figures */
u32 rdcu_kq_flags(void)
{
    return cb != NULL ? cb->flags : 0;
}

/* the mouse block's wheel word, for RDCU_FN_INPUT (record 0007, section 12) */
u32 rdcu_kq_wheel(void)
{
    return cb != NULL ? cb->wheel_ctl : 0;
}

/* record 0003, section 3.2: the count of INT 16h AX=0305h calls the shell has
   kept, and in *bx the BX of the last; the count read first, so that BX is at
   least as new as it */
u32 rdcu_kq_typematic(u32 *bx)
{
    u32 seq;
    if (cb == NULL) return 0;
    seq = cb->tm_seq;
    *bx = (u32)cb->tm_bl | ((u32)cb->tm_bh << 8);
    return seq;
}

/* Record 0049 keeps the 0.8 comparison profile. Without the pointer
   block, keep record 0003's per-report mailbox and AUX accounting. */
static s32 m_dx, m_dy, m_dz, b_dx, b_dy, b_dz;
static u32 m_buttons, m_last_buttons, m_mb_last;
static int m_dirty, abs_have, abs_x, abs_y;

static s32 packet_dx, packet_dy, usb_wheel, packet_wheel;
static u8 usb_buttons, packet_buttons;
static int packet_dirty, packet_rebase;
static int usb_abs_have, usb_abs_x, usb_abs_y;
static u32 report_token, route_generation, relay_serial;
static u8 last_route;
static u16 last_reader_flags;
static int have_report;

/* The admitted wire report, little endian and fixed at 16 bytes (record 0049, section 3).
   Keep its layout available to the image in either API profile. */
#pragma pack(push, 1)
struct ptr_report {
    int16_t dx, dy;
    uint16_t x, y;
    int8_t wheel;
    uint8_t buttons, source, flags;
    uint32_t seq;
};
#pragma pack(pop)
#define PTR_ABSOLUTE 1
#define PTR_OVERRUN  2
static struct ptr_report last_report;

void rdcu_ptr_init(u32 lin)
{
    ptr = (volatile struct rdcu_ptr_res *)lin;
    if (ptr && ptr->version != RDCU_PTR_RES_VERSION_1) ptr = NULL;
    last_report.seq = 0;
    report_token = route_generation = relay_serial = 0;
    last_route = 0;
    last_reader_flags = 0xFFFF;        /* no flags sampled yet */
    have_report = 0;
    usb_abs_have = packet_dirty = packet_rebase = 0;
    packet_dx = packet_dy = usb_wheel = packet_wheel = 0;
    usb_buttons = packet_buttons = 0;
    m_dx = m_dy = m_dz = b_dx = b_dy = b_dz = 0;
    m_buttons = m_last_buttons = m_mb_last = 0;
    m_dirty = abs_have = 0;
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
static u8 wheel_mode  = 1;      /* 0 off, 1 Up/Down arrows, 2 PgUp/PgDn */
static u8 wheel_lines = 3;      /* key strokes per notch */
static u8 wheel_inv;            /* reverse the scroll direction */

static void wheel_to_keys(int dz)
{
    u8 key, b[4];
    int up, n;
    if (!wheel_mode || !dz)
        return;
    up = dz > 0;
    if (wheel_inv) up = !up;
    if (dz < 0) dz = -dz;
    if (dz > 4) dz = 4;                         /* a fast spin should not flood the queue */
    if (wheel_mode == 2) key = up ? 0x49 : 0x51;        /* PgUp / PgDn */
    else                 key = up ? 0x48 : 0x50;        /* Up / Down */
    for (n = dz * wheel_lines; n > 0; n--) {
        if (kq_space() < 4 + KQ_RESERVE)
            break;
        b[0] = 0xE0; b[1] = key;                /* extended make */
        b[2] = 0xE0; b[3] = (u8)(key | 0x80);   /* extended break */
        plat_key(b, 4);
    }
}
/* Back and forward (buttons 4 and 5) -> Alt+Left / Alt+Right, on the press, for the DOS
   screen and Windows 1.x / 2.x, whose mouse calls and packets carry three buttons (design
   record 0003, section 6.11). Not while the Windows 3.x mouse driver reads the mailbox, which
   types them itself, nor for a program that reads the wheel through INT 33h.
   A key the user holds is not released: with Alt down the arrow goes alone, and with that
   arrow down the click waits. A sequence goes in whole, leaving the releases' room free, or
   the click waits for the next call; later clicks wait behind it. */
static void side_send(void)
{
    u8 b[6], alt, key, st;
    int n;

    if ((cb->flags & CBF_WINMBOX) || (cb->wheel_ctl & 1)) {
        side_n = 0;
        side_q = 0;
        return;
    }
    while (side_n) {
        n = (int)(side_q & 1);                          /* 0 back, 1 forward */
        if (kb_held & (0x0C << (2 * n)))
            return;
        key = (u8)(n ? 0x4D : 0x4B);                    /* Right, Left */
        alt = (u8)(kb_held & 0x03);
        if (!alt) {
            /* a byte of the PC's own keyboard the BIOS has not read yet may be Alt */
            st = inb(0x64);
            if ((st & 0x21) == 0x01)
                return;
            if (RDCU_BIOS_KBFLAGS & 0x08) {
                /* Alt down there, unless a release of ours is still on its way */
                if ((st & 0x02) || cb->kq_head != cb->kq_tail || kq2_head != kq2_tail)
                    return;
                alt = 1;
            }
        }
        n = 0;
        if (!alt) b[n++] = 0x38;                        /* Alt make */
        b[n++] = 0xE0; b[n++] = key;
        b[n++] = 0xE0; b[n++] = (u8)(key | 0x80);
        if (!alt) b[n++] = 0xB8;                        /* Alt break */
        if (kq_space() < n + KQ_RESERVE)
            return;
        side_q >>= 1;
        side_n--;
        plat_key(b, n);
    }
}

static void side_to_keys(u8 old, u8 now)
{
    u8 pressed = (u8)(now & ~old);
    int i;

    if (!(pressed & 0x18) || (rdcu_opts & OPT_NOKBC))
        return;                         /* /NOKBC: no keys, and port 64h is not asked */
    for (i = 0; i < 2; i++)
        if ((pressed & (8 << i)) && side_n < 32)
            side_q |= (u32)i << side_n++;
    side_send();
}
/* Record 0003, sections 6.4 and 6.6: standalone BIOS delivery may
   coexist with the DOS mailbox. Windows standard mode takes the mailbox alone. */
static int c2_direct(void)
{
    return (cb->flags & (CBF_C2H | CBF_AUXBIOS)) == (CBF_C2H | CBF_AUXBIOS);
}
static int c2_space(void)
{
    return C2QLEN - 1 - (int)((cb->c2_head - cb->c2_tail + C2QLEN) % C2QLEN);
}
static void c2_put(u8 st, u8 x, u8 y)
{
    u8 h = cb->c2_head;
    cb->c2q[h][0] = st;
    cb->c2q[h][1] = x;
    cb->c2q[h][2] = y;
    cb->c2q[h][3] = 0;
    cb->c2_head = (u8)((h + 1) % C2QLEN);
    rdcu_kqst.c2++;
}

/* convert accumulated motion into PS/2 packets */
/* Design record 0003, section 6.4 (not WINUSB's): with the mailbox and the BIOS's
   pointing device both in use, the part of the waiting motion the mailbox has
   already taken, so that it takes each report's motion once. */
static void compat_flush(void)
{
    int wheel = (cb->flags & CBF_WHEEL4) != 0;
    int need = wheel ? 4 : 3;
    cb->c2_btn = (u8)(m_buttons & 7);
    if (cb->flags & CBF_MBOX) {
        /* WINMOUSE.DRV in standard mode: no 8042 round trip, the driver reads the mailbox */
        if (m_dirty) {
            cb->mb_dx = (short)clamp((s32)cb->mb_dx + m_dx - b_dx, 32000);
            cb->mb_dy = (short)clamp((s32)cb->mb_dy + m_dy - b_dy, 32000);
            cb->mb_dz = (signed char)clamp((s32)cb->mb_dz + m_dz - b_dz, 127);
            cb->mb_btn = (u8)((m_buttons | cb->ps2_btn) & 0x1F);
            /* presses are latched: a click shorter than a timer tick is not lost */
            cb->mb_flags |= (u8)((((m_buttons & ~m_mb_last) & 7) << 4) |
                                 (((m_buttons & ~m_mb_last) & 0x18) >> 2));
            m_mb_last = m_buttons;
            cb->mb_seq++;
        }
        /* Section 6.4: while the BIOS's pointing device is enabled its reader (Windows
           2's own mouse driver, a DOS mouse driver loaded after a reset of the
           provider) gets the packets as well; the mailbox alone otherwise, and
           always while the Windows 3.x mouse driver reads it (record 0006, M6). */
        if (!(cb->flags & CBF_AUXBIOS) || (cb->flags & CBF_WINMBOX)) {
            b_dx = b_dy = b_dz = 0;
            m_dx = m_dy = m_dz = 0;
            m_dirty = 0;
            m_last_buttons = m_buttons;
            kq_drain();
            return;
        }
    }
    if ((rdcu_opts & OPT_NOKBC) || !(cb->flags & (CBF_AUXWIN | CBF_AUXBIOS))) {
        /* /NOKBC, or nobody reads the aux port: drop the motion instead of filling the 8042 */
        b_dx = b_dy = b_dz = 0;
        m_dx = m_dy = m_dz = 0;
        m_dirty = 0;
        m_last_buttons = m_buttons;
        kq_drain();
        return;
    }
    while (m_dirty && (c2_direct() ? c2_space() > 0 : kq_space() >= need + KQ_RESERVE)) {
        int dx = clamp(m_dx, 255), dy = clamp(-m_dy, 255), dz = clamp(-m_dz, 7);
        u8 b0 = (u8)(0x08 | (m_buttons & 7));
        if (dx < 0) b0 |= 0x10;
        if (dy < 0) b0 |= 0x20;
        if (c2_direct()) {
            c2_put(b0, (u8)dx, (u8)dy);
        } else {
            kq_put(0xD3, b0);
            kq_put(0xD3, (u8)dx);
            kq_put(0xD3, (u8)dy);
            if (wheel) kq_put(0xD3, (u8)dz);
        }
        m_dx -= dx;
        m_dy += dy;
        if (wheel) m_dz += dz;
        else m_dz = 0;
        m_last_buttons = m_buttons;
        m_dirty = (m_dx || m_dy || m_dz);
    }
    b_dx = m_dx;
    b_dy = m_dy;
    b_dz = m_dz;
    kq_drain();
}

/* Design record 0003, section 6.7 (not WINUSB's): what compat_flush could not send for
   want of room waits for no new report: each timer call sends it as room comes, so a
   button's release reaches the reader although the mouse sends nothing more. */
static void compat_pending(void)
{
    if (m_dirty) compat_flush();
}

static void compat_mouse(int dx, int dy, int dz, int buttons)
{
    mouse_speed(&dx, &dy);
    if (dz && !(cb->wheel_ctl & 1))
        wheel_to_keys(dz);              /* scroll through the cursor keys (pre-wheel software) */
    side_to_keys((u8)m_buttons, (u8)buttons);
    m_dx += dx; m_dy += dy; m_dz += dz;
    m_buttons = (u32)buttons;
    if (dx || dy || dz || m_buttons != m_last_buttons) m_dirty = 1;
    compat_flush();
}

/* Tablet: WINMOUSE.DRV in standard mode takes the position as it is; DOS mouse drivers only
   know relative motion, which is made from the change of position (1024 steps across).
   Here (design record 0003, section 6.1) the shell's INT 33h provider reads the position
   from the mailbox too, a wheel notch becomes cursor keys in that branch as it does for a
   mouse, and the relative motion's Y is positive downwards, as compat_mouse takes it. */
static void compat_mouse_abs(int x, int y, int dz, int buttons)
{
    if (cb->flags & CBF_MBOX) {
        cb->mb_absx = (u16)x;
        cb->mb_absy = (u16)y;
        cb->mb_flags |= 1;
        if (dz && !(cb->wheel_ctl & 1))
            wheel_to_keys(dz);
        side_to_keys((u8)m_buttons, (u8)buttons);
        m_dz += dz;
        m_buttons = (u32)buttons;
        m_dirty = 1;
        compat_flush();
        return;
    }
    x >>= 6;
    y >>= 6;
    if (!abs_have) {
        abs_have = 1;
        abs_x = x;
        abs_y = y;
    }
    compat_mouse(x - abs_x, y - abs_y, dz, buttons);
    abs_x = x;
    abs_y = y;
}
static int mailbox_reader(void)
{
    if (last_route == RDCU_PTR_ROUTE_RELEASED) return 0;
    if (cb->flags & CBF_WINMBOX) return 1;
    return (cb->flags & CBF_MBOX) &&
           last_route != RDCU_PTR_ROUTE_COMBINED_BIOS_CLAIMED &&
           last_route != RDCU_PTR_ROUTE_RELAY_LIVE;
}

static int standalone_packets(void)
{
    return last_route == RDCU_PTR_ROUTE_STANDALONE && !peer_owns_aux() &&
           !(cb->flags & CBF_WINMBOX) &&
           (cb->flags & (CBF_AUXWIN | CBF_AUXBIOS)) &&
           (!(cb->flags & CBF_MBOX) || (cb->flags & CBF_AUXBIOS));
}

static void sync_pointer_route(void)
{
    u16 flags = cb->flags & (CBF_MBOX | CBF_WINMBOX | CBF_AUXBIOS | CBF_AUXWIN | CBF_C2H | CBF_WHEEL4);
    u32 generation = ptr->route_generation;
    u8 route = ptr->route;

    u32 serial = 0;
    int changed_route;

    if (route == RDCU_PTR_ROUTE_RELAY_LIVE)
        serial = (u32)ptr->relay_serial[0] | ((u32)ptr->relay_serial[1] << 8) |
                 ((u32)ptr->relay_serial[2] << 16);
    changed_route = generation != route_generation || route != last_route ||
                    serial != relay_serial;
    if (changed_route || flags != last_reader_flags) {
        /* The shell clears unread mailbox fields before admitting a reader.
           For a packet-format or BIOS flag change, retain the last sent
           buttons and resample the current state without the old motion. */
        usb_abs_have = packet_dirty = packet_rebase = 0;
        if (changed_route) {
            /* The shell seeds each live serial. */
            packet_buttons = route == RDCU_PTR_ROUTE_RELAY_LIVE ? usb_buttons : 0;
        } else if (last_reader_flags != 0xFFFF && standalone_packets() &&
                   !(rdcu_opts & OPT_NOKBC)) {
            packet_rebase = 1;
        }
        packet_dx = packet_dy = usb_wheel = 0;
        packet_wheel = 0;
        relay_serial = serial;
        route_generation = generation;
        last_route = route;
        last_reader_flags = flags;
    }
}

/* Record 0049, section 3. The image runs with IF clear, including across
   ring consumption and publication. The shell's BIOS callback and retirement
   step commit the same masks under CLI. No scratch survives this exclusion
   other than USB wheel/packet work tied to the current route generation. */
static u8 pointer_held(void)
{
    return (u8)(ptr->usb_held | ptr->winhid_held | ptr->bios_held);
}

static void publish_buttons(int reader)
{
    u8 held = pointer_held();
    u8 pressed = (u8)(held & ~cb->mb_btn);
    if (reader)
        cb->mb_flags |= (u8)(((pressed & 7) << 4) | ((pressed & 0x18) >> 2));
    cb->mb_btn = held;
    cb->mb_seq++;
}

static u16 move_absolute(u16 pos, int delta)
{
    s32 next = (s32)pos + (s32)delta * 64;
    if (next < 0) return 0;
    if (next > 65535) return 65535;
    return (u16)next;
}

static void publish_motion(int x, int y, int absolute)
{
    if (absolute) {
        cb->mb_dx = cb->mb_dy = 0;
        cb->mb_absx = (u16)x;
        cb->mb_absy = (u16)y;
        cb->mb_flags |= 1;
    } else if (cb->mb_flags & 1) {
        cb->mb_absx = move_absolute(cb->mb_absx, x);
        cb->mb_absy = move_absolute(cb->mb_absy, y);
    } else {
        cb->mb_dx = (short)clamp((s32)cb->mb_dx + x, 32000);
        cb->mb_dy = (short)clamp((s32)cb->mb_dy + y, 32000);
    }
}

/* The shell owns the token and invalidates the ring on retirement. With no
   intervening shell entry, all popped records belong to the checked token and
   generation. A route change marks the old prefix for held-state processing. */
static void publish_winhid(int reader, s32 *wheel)
{
    unsigned n;
    u32 token = ptr->slot.live ? ptr->slot.token : 0;

    if (token != report_token) {
        last_report.seq = 0;
        report_token = token;
        have_report = 0;
    }
    if (!token) return;

    for (n = 0; n < 4 && ptr->count; ++n) {
        struct ptr_report report;
        u8 *bytes = (u8 *)&report;
        const u8 *prior = (const u8 *)&last_report;
        int held_only = ptr->held_only != 0;
        unsigned i;
        u32 delta;

        for (i = 0; i < sizeof(report); ++i) bytes[i] = ptr->reports[ptr->tail][i];
        ptr->tail = (ptr->tail + 1) % 4;
        ptr->count--;
        if (held_only) ptr->held_only--;
        delta = report.seq - last_report.seq;
        if (!delta) {
            for (i = 0; i < sizeof(report) && bytes[i] == prior[i]; ++i) ;
            if (!have_report || i != sizeof(report)) ptr->rejected_sequence++;
            continue;
        }
        if (delta >= 0x80000000UL) {
            ptr->rejected_sequence++;
            continue;
        }
        if (delta != 1) ptr->gaps++;
        if (report.flags & PTR_OVERRUN) ptr->overruns++;
        /* WINHID serves only a mailbox, so it has no relative packet baseline.
           Lost reports contribute no deltas. The next snapshot still applies. */
        if (ptr->ring_overrun) {
            ptr->overruns++;
            ptr->ring_overrun = 0;
        }
        last_report = report;
        have_report = 1;
        ptr->winhid_held = report.buttons;
        if (!held_only) {
            if (reader)
                publish_motion((report.flags & PTR_ABSOLUTE) ? report.x : report.dx,
                               (report.flags & PTR_ABSOLUTE) ? report.y : report.dy,
                               report.flags & PTR_ABSOLUTE);
            *wheel += report.wheel;
        }
        publish_buttons(reader && !held_only);
    }
}

static void flush_packets(int relay)
{
    int direct = relay || c2_direct();
    int wheel_byte = !direct && (cb->flags & CBF_WHEEL4);
    int need = wheel_byte ? 4 : 3;

    if (rdcu_opts & OPT_NOKBC) {        /* no PS/2 mouse data, by either way */
        packet_dx = packet_dy = packet_wheel = 0;
        packet_dirty = packet_rebase = 0;
        packet_buttons = usb_buttons;
        return;
    }
    while ((packet_rebase || packet_dirty || (wheel_byte && packet_wheel)) &&
           (direct ? c2_space() > 0 : kq_space() >= need + KQ_RESERVE)) {
        int dx = packet_rebase ? 0 : clamp(packet_dx, 255);
        int dy = packet_rebase ? 0 : clamp(-packet_dy, 255);
        u8 b0 = (u8)(0x08 | (usb_buttons & 7));
        if (dx < 0) b0 |= 0x10;
        if (dy < 0) b0 |= 0x20;
        if (direct) {
            c2_put(b0, (u8)dx, (u8)dy);
        } else {
            kq_put(0xD3, b0);
            kq_put(0xD3, (u8)dx);
            kq_put(0xD3, (u8)dy);
            if (wheel_byte) {
                int dz = packet_rebase ? 0 : clamp(-packet_wheel, 7);
                kq_put(0xD3, (u8)dz);
                packet_wheel += dz;
            }
        }
        packet_dx -= dx;
        packet_dy += dy;
        packet_buttons = usb_buttons;
        packet_rebase = 0;
        packet_dirty = (packet_dx || packet_dy);
    }
}

static void ps2_flush(void)
{
    int reader, software_wheel, standalone, aux_wheel;
    s32 wheel, pad_wheel;

    sync_pointer_route();
    reader = mailbox_reader();
    software_wheel = (cb->wheel_ctl & 1) != 0;
    standalone = standalone_packets() && !(rdcu_opts & OPT_NOKBC);
    /* Only the physical four-byte sink takes wheel packets (record 0003,
       sections 6.4 and 6.6). A serving software wheel reader has priority. */
    aux_wheel = standalone && !c2_direct() && (cb->flags & CBF_WHEEL4);
    /* A built-in pad's scroll reaches a program that asks for the wheel and types no keys
       (record 0058, section 6). */
    wheel = pad_wheel = 0;
    publish_winhid(reader, &pad_wheel);
    if (cb->mb_btn != pointer_held()) publish_buttons(reader);
    if (!reader) {
        cb->mb_dx = cb->mb_dy = 0;
        cb->mb_flags &= (u8)~1;
    }
    if (aux_wheel && !(software_wheel && reader)) {
        /* Only USB notches enter AUX. Retry already routed notches
           without reapplying the software wheel policy. */
        packet_wheel = clamp(packet_wheel + usb_wheel, 32000);
    } else {
        wheel += usb_wheel;
    }
    usb_wheel = 0;
    if (software_wheel) {
        wheel += pad_wheel;
        if (reader && wheel) {
            cb->mb_dz = (signed char)clamp((s32)cb->mb_dz + wheel, 127);
            cb->mb_seq++;
        }
    } else if (!(rdcu_opts & OPT_NOKBC)) {
        wheel_to_keys(clamp(wheel, 4));
    }

    /* Record 0049, section 5.3: the live relay uses the three-byte BIOS
       packet in the C2 ring even if no standalone BIOS handler is kept. */
    if (last_route == RDCU_PTR_ROUTE_RELAY_LIVE) flush_packets(1);
    else if (standalone) flush_packets(0);
}

static void usb_pointer(int x, int y, int dz, int buttons, int absolute)
{
    int reader, standalone, format_changed;
    int dx = x, dy = y;
    u8 old = usb_buttons;
    u8 next = (u8)(buttons & 0x1F);
    int edge = old != next;

    sync_pointer_route();
    standalone = standalone_packets();
    format_changed = absolute != usb_abs_have;
    if (format_changed) {
        /* Motion from the old format cannot seed the new baseline. */
        packet_dx = packet_dy = 0;
        packet_dirty = (old != packet_buttons);
    }
    /* A new button state cannot relabel motion already staged under
       the old state. Keep the latest snapshot if the queue is full. */
    if (edge && (packet_dirty || packet_rebase)) {
        if (standalone && last_route != RDCU_PTR_ROUTE_RELAY_LIVE) flush_packets(0);
        else if (last_route == RDCU_PTR_ROUTE_RELAY_LIVE) flush_packets(1);
    }
    reader = mailbox_reader();
    side_to_keys(old, next);
    usb_buttons = next;
    ptr->usb_held = usb_buttons;
    cb->c2_btn = (u8)(usb_buttons & 7);
    usb_wheel = clamp(usb_wheel + dz, 32000);
    if (format_changed) packet_dirty = (usb_buttons != packet_buttons);
    if (absolute) {
        /* The mailbox keeps full positions. Only the USB packet sink needs
           a 1024-step baseline, including when both sinks are serving. */
        dx = usb_abs_have ? (x >> 6) - usb_abs_x : 0;
        dy = usb_abs_have ? (y >> 6) - usb_abs_y : 0;
        usb_abs_x = x >> 6;
        usb_abs_y = y >> 6;
    }
    usb_abs_have = absolute;
    mouse_speed(&dx, &dy);
    if (reader) publish_motion(absolute ? x : dx, absolute ? y : dy, absolute);
    if (absolute || dx || dy || old != usb_buttons) publish_buttons(reader);
    if (standalone || last_route == RDCU_PTR_ROUTE_RELAY_LIVE) {
        packet_dx = clamp(packet_dx + dx, 32000);
        packet_dy = clamp(packet_dy + dy, 32000);
        if (dx || dy || usb_buttons != packet_buttons) packet_dirty = 1;
        /* Send standalone edges immediately. Four-byte motion still
           waits for wheel arbitration when the buttons have not changed.
           The relay sends an edge at once too, so a press and a release
           between two polls reach the peer's sink as two packets. */
        if (edge && last_route == RDCU_PTR_ROUTE_RELAY_LIVE) flush_packets(1);
        if (standalone && (edge || c2_direct() || !(cb->flags & CBF_WHEEL4)))
            flush_packets(0);
    }
}

void plat_mouse(int dx, int dy, int dz, int dw, int buttons)
{
    (void)dw;
    /* /NOKBC too: INT 33h reads the mailbox; what would reach the keyboard
       controller is stopped where it is made */
    if (cb == NULL) return;
    rdcu_kqst.mouse++;
    if (ptr) usb_pointer(dx, dy, dz, buttons, 0);
    else compat_mouse(dx, dy, dz, buttons);
}

void plat_mouse_abs(int x, int y, int dz, int dw, int buttons)
{
    (void)dw;
    if (cb == NULL) return;             /* /NOKBC: as in plat_mouse */
    if (ptr) {
        usb_pointer(x, y, dz, buttons, 1);
    } else {
        if (!(cb->flags & CBF_MBOX)) rdcu_kqst.mouse++;
        compat_mouse_abs(x, y, dz, buttons);
    }
}
/* lock key state from the BIOS data area -> USB LED bits (num 1, caps 2, scroll 4) */
u8 plat_kbd_leds(void)
{
    u8 f = *(volatile u8 *)0x417;
    return (u8)(((f >> 5) & 1) | (((f >> 6) & 1) << 1) | (((f >> 4) & 1) << 2));
}
