/* kqmodel.c - src/dos/rdcukq.c's drain of the keyboard controller's queue
   against a model of the controller's status and of the two 8259s (design
   record 0003, section 6.10; issue 0015).

   Written new in rdc-usb-dos; test code, not a driver of this project. Built
   for the build host with Open Watcom 2 and run by scripts\build.ps1 -Target
   src; a failure stops the build, and altered copies (kqalter.py) must each
   fail it.

   rdcucpu.h's ports are inline instructions, so this file stands in for it
   and for rdcutest.h (their guards defined here) and includes rdcukq.c. The
   model holds one byte in the controller's output buffer, the keyboard's or
   the auxiliary device's, what reads it away, the two mask registers and the
   second 8259's IRQ 12 bits. */
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#define RDCUCPU_H
#define RDCUTEST_H
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned long u32;
typedef signed char s8;
typedef signed short s16;
typedef signed long s32;
#define OPT_NOKBC 1u
#define OPT_NOHID 2u
struct rdcu_kq_stats {
    u32 bytes, peak, full, mouse, c2;
};
static u32 rdcu_opts;
static u32 now;
static u32 rdcu_ms(void) { return now; }
static void rdcu_log(const char *fmt, ...) { (void)fmt; }

static u8 st64, imr1, imr2, irr2, isr2, ocw2;
static unsigned taken, sent, badport;
static unsigned commands, status_reads, busy_writes, commands_at_data;
static unsigned tail_at_data, ibf_clear_after;
static int hold_ibf;
static u8 last_cmd, last_data;
static unsigned arrive_after;       /* a byte of the PC's comes after this many status reads */

static u8 inb(u16 p)
{
    switch (p) {
    case 0x64:
        status_reads++;
        if (ibf_clear_after && (st64 & 0x02) && --ibf_clear_after == 0)
            st64 &= (u8)~0x02;
        if (arrive_after && --arrive_after == 0) {
            u8 was = st64;

            st64 |= 0x01;
            return was;
        }
        return st64;
    case 0x60: taken++; st64 &= (u8)~0x21; return 0x55;
    case 0x21: return imr1;
    case 0xA1: return imr2;
    case 0xA0: return ocw2 == 0x0B ? isr2 : irr2;
    }
    badport++;
    return 0xFF;
}

static void outb(u16 p, u8 v);

static u8 kbflags;                      /* the BIOS's keyboard flags, 0040:0017 */
#define RDCU_BIOS_KBFLAGS kbflags
static u8 kbflags3;                     /* 0040:0096, bit 1: an E0h held */
#define RDCU_BIOS_KBFLAGS3 kbflags3
static u16 biosw[0x42];                 /* the BIOS's data area, by words */
#define RDCU_BIOS_WORD(off) biosw[(off) / 2]
#define RDCU_API_V09 1
#include "../../src/include/rdcuapi.h"
#include "rdcuptr.h"
#include "rdcukq.c"

static void outb(u16 p, u8 v)
{
    switch (p) {
    case 0x64:
        last_cmd = v;
        commands++;
        if (hold_ibf) st64 |= 0x02;
        return;
    case 0x60:
        if ((st64 & 0x02) || commands == 0) busy_writes++;
        commands_at_data = commands;
        tail_at_data = cb->kq_tail;
        last_data = v;
        sent++;
        return;
    case 0xA0:
        if (v != 0x0A && v != 0x0B) badport++;
        ocw2 = v;
        return;
    }
    badport++;
}

void mouse_speed(int *dx, int *dy) { (void)dx; (void)dy; }

static struct rdcu_kq blk;
static unsigned checks, failures;

static void check(int ok, const char *what)
{
    checks++;
    if (!ok) {
        failures++;
        printf("kqmodel: FAIL %s (taken %u, sent %u)\n", what, taken, sent);
    }
}

static void polls(int n, u32 step)
{
    while (n-- > 0) {
        now += step;
        rdcu_kq_poll();
    }
}

/* a fresh controller, one key byte queued and an auxiliary byte waiting, IRQ 12 and the
   cascade open */
static void fresh(void)
{
    static const u8 rel = 0x9E;
    memset(&blk, 0, sizeof(blk));
    kq2_head = kq2_tail = 0;
    aux_timed = 0;
    aux_tail = 0;
    rdcu_kq_init((u32)&blk);
    imr1 = imr2 = irr2 = isr2 = 0;
    ocw2 = 0x0A;
    taken = sent = 0;
    now += 100000UL;
    st64 = 0x21;
    plat_key(&rel, 1);                  /* the first look at the waiting byte */
    check(taken == 0 && sent == 0, "first look");
}

static void command_timeout(u8 cmd, u8 data)
{
    fresh();
    blk.kq_tail = WIN_KQLEN - 1;
    blk.kq_head = 0;
    blk.kq[blk.kq_tail] = (u16)(((u16)cmd << 8) | data);
    commands = status_reads = busy_writes = commands_at_data = 0;
    st64 = 0;
    hold_ibf = 1;
    kq_drain();
    check(status_reads == 10002 && commands == 1 && last_cmd == cmd, "bounded IBF wait");
    check(sent == 0 && busy_writes == 0 && blk.kq_tail == WIN_KQLEN - 1,
          "busy controller: data and tail held");
    kq_drain();
    check(commands == 1 && sent == 0 && blk.kq_tail == WIN_KQLEN - 1,
          "IBF still set at next drain");
    hold_ibf = 0;
    st64 = 0;
    kq_drain();
    check(commands == 2 && last_cmd == cmd && sent == 1 && last_data == data &&
          commands_at_data == 2 && busy_writes == 0 && blk.kq_tail == 0,
          "retry sends the entry once");
    check(tail_at_data == WIN_KQLEN - 1, "retry holds tail through data write");
    kq_drain();
    check(commands == 2 && sent == 1 && blk.kq_tail == 0, "queue empty after retry");

    blk.kq_tail = WIN_KQLEN - 1;
    commands = status_reads = sent = 0;
    ibf_clear_after = 10000;
    hold_ibf = 1;
    kq_drain();
    check(status_reads == 10002 && commands == 1 && last_cmd == cmd &&
          sent == 1 && last_data == data && busy_writes == 0 && blk.kq_tail == 0,
          "IBF clear on last poll sends the entry once");
    check(tail_at_data == WIN_KQLEN - 1, "last poll holds tail through data write");
    hold_ibf = 0;
}

/* Wrap the ring at the stalled entry so a dropped entry also moves the tail
   across the boundary. Each call's port writes must match just one entry. */
static void mixed_timeout(const u16 *entries, const char *name)
{
    unsigned i, tail;
    u8 cmd, data;

    fresh();
    blk.kq_tail = WIN_KQLEN - 3;
    blk.kq_head = 2;
    for (i = 0; i < 5; i++)
        blk.kq[(blk.kq_tail + i) % WIN_KQLEN] = entries[i];

    st64 = 0;
    for (i = 0; i < 5; i++) {
        tail = (WIN_KQLEN - 3 + i) % WIN_KQLEN;
        cmd = (u8)(entries[i] >> 8);
        data = (u8)entries[i];
        commands = sent = busy_writes = 0;
        if (i == 2) {
            hold_ibf = 1;
            kq_drain();
            check(commands == 1 && last_cmd == cmd && sent == 0 &&
                  blk.kq_tail == tail && blk.kq[tail] == entries[i], name);
            kq_drain();
            check(commands == 1 && sent == 0 && blk.kq_tail == tail, name);
            hold_ibf = 0;
            st64 = 0;
            commands = sent = busy_writes = 0;
        }
        kq_drain();
        check(commands == 1 && last_cmd == cmd && sent == 1 && last_data == data &&
              commands_at_data == 1 && busy_writes == 0 && tail_at_data == tail &&
              blk.kq_tail == (tail + 1) % WIN_KQLEN, name);
    }
    kq_drain();
    check(commands == 1 && sent == 1 && blk.kq_tail == 2, name);
}

static struct rdcu_ptr_res pointer;

static void pointer_fresh(u16 flags)
{
    memset(&blk, 0, sizeof(blk));
    memset(&pointer, 0, sizeof(pointer));
    pointer.version = RDCU_PTR_RES_VERSION_1;
    pointer.slot.live = 1;
    pointer.slot.token = 1;
    blk.flags = flags;
    st64 = 2;
    taken = sent = commands = 0;
    rdcu_opts = 0;
    kq2_head = kq2_tail = 0;
    rdcu_kq_init((u32)&blk);
    rdcu_ptr_init((u32)&pointer);
}

static void report(u32 seq, int x, int y, int wheel, u8 held, u8 flags)
{
    u8 *r = pointer.reports[pointer.head];
    int xy = (flags & 1) ? 4 : 0;

    if (pointer.count == 4) {
        pointer.tail = (pointer.tail + 1) % 4;
        pointer.ring_overrun = 1;
        if (pointer.held_only) pointer.held_only--;
    } else {
        pointer.count++;
    }
    memset(r, 0, 16);
    r[xy] = (u8)x;
    r[xy + 1] = (u8)(x >> 8);
    r[xy + 2] = (u8)y;
    r[xy + 3] = (u8)(y >> 8);
    r[8] = (u8)wheel;
    r[9] = held;
    r[10] = 2;
    r[11] = flags;
    r[12] = (u8)seq;
    r[13] = (u8)(seq >> 8);
    r[14] = (u8)(seq >> 16);
    r[15] = (u8)(seq >> 24);
    pointer.head = (pointer.head + 1) % 4;
}

static void pointer_cases(void)
{
    u8 seq;
    unsigned i;

    pointer_fresh(CBF_MBOX);
    report(1, 3, -2, 0, 1, 0);
    rdcu_kq_poll();
    check(blk.mb_dx == 3 && blk.mb_dy == -2 && blk.mb_btn == 1 &&
          (blk.mb_flags & 0x10) && blk.mb_seq == 1 && pointer.count == 0,
          "0049 poll publication");
    seq = blk.mb_seq;
    report(1, 3, -2, 0, 1, 0);
    report(1, 4, -2, 0, 0, 0);
    report(0, 4, 0, 0, 0, 0);
    report(0x80000001UL, 4, 0, 0, 0, 0);
    rdcu_kq_poll();
    check(blk.mb_seq == seq && blk.mb_dx == 3 && pointer.rejected_sequence == 3,
          "0049 retry and invalid sequence");

    pointer_fresh(CBF_WINMBOX);
    report(0, 88, 0, 0, 0, 0);
    report(0x7fffffffUL, 1, 9, 0, 2, 0);
    report(0x80000000UL, 30, 50, 0, 0, 1);
    report(0x80000001UL, -1, 2, 0, 0, 0);
    rdcu_kq_poll();
    check(pointer.gaps == 1 && pointer.rejected_sequence == 1 &&
          blk.mb_dx == 0 && blk.mb_dy == 0 && blk.mb_absx == 0 &&
          blk.mb_absy == 178 && (blk.mb_flags & 0x21) == 0x21 && blk.mb_btn == 0,
          "0049 first gap and absolute supersession with a short click");
    blk.mb_flags = 0;
    report(0x80000002UL, 5, -2, 0, 0, 0);
    rdcu_kq_poll();
    check(blk.mb_dx == 5 && blk.mb_dy == -2, "0049 relative after consumption");

    pointer_fresh(CBF_MBOX);
    plat_mouse(0, 0, 0, 0, 1);
    report(1, 0, 0, 0, 1, 0);
    rdcu_kq_poll();
    blk.mb_flags = 0;
    plat_mouse(0, 0, 0, 0, 0);
    rdcu_kq_poll();
    check(blk.mb_btn == 1 && !blk.mb_flags && !pointer.usb_held,
          "0049 overlapping holds survive USB retirement");
    plat_mouse(0, 0, 0, 0, 1);
    rdcu_kq_poll();
    pointer.slot.live = pointer.winhid_held = 0;
    rdcu_kq_poll();
    check(blk.mb_btn == 1 && !blk.mb_flags && pointer.usb_held == 1,
          "0049 overlapping holds survive winhid retirement");

    pointer_fresh(CBF_MBOX);
    plat_mouse(0, 0, 2, 0, 0);
    blk.wheel_ctl = 1;
    report(1, 0, 0, 3, 0, 0);
    rdcu_kq_poll();
    check(blk.mb_dz == 5 && blk.kq_head == 0, "0049 wheel policy sampled at poll");
    blk.wheel_ctl = 0;
    report(2, 0, 0, 1, 0, 0);
    rdcu_kq_poll();
    check(blk.kq_head == 0 && kq2_head == 0 && blk.mb_dz == 5, "0058 a pad's scroll types no keys");
    plat_mouse(0, 0, 1, 0, 0);
    rdcu_kq_poll();
    check(blk.kq_head == 12 && blk.kq[0] == 0xD2E0 && blk.kq[1] == 0xD248 &&
          blk.kq[2] == 0xD2E0 && blk.kq[3] == 0xD2C8 && blk.mb_dz == 5,
          "0049 whole wheel key groups retain unread wheel");
    rdcu_opts = OPT_NOKBC;
    report(3, 0, 0, 1, 4, 0);
    plat_mouse(0, 0, 1, 0, 0);
    rdcu_kq_poll();
    check(blk.kq_head == 12 && blk.mb_dz == 5 && blk.mb_btn == 4,
          "0049 NOKBC discards keys and keeps software buttons");
    blk.wheel_ctl = 1;
    report(4, 0, 0, 1, 0, 0);
    rdcu_kq_poll();
    check(blk.kq_head == 12 && blk.mb_dz == 6, "0049 NOKBC software wheel");

    pointer_fresh(CBF_MBOX | CBF_AUXBIOS);
    pointer.route = RDCU_PTR_ROUTE_RELAY_LIVE;
    blk.wheel_ctl = 1;
    report(1, 8, 7, 3, 2, 0);
    rdcu_kq_poll();
    check(!blk.mb_dx && !blk.mb_dy && !blk.mb_dz && !blk.mb_flags &&
          blk.mb_btn == 2 && !blk.kq_head && !blk.c2_head,
          "0049 relay fences mailbox and discards wheel without a reader");
    blk.flags |= CBF_WINMBOX;
    report(2, 3, 4, 1, 0, 0);
    rdcu_kq_poll();
    check(blk.mb_dx == 3 && blk.mb_dy == 4 && blk.mb_dz == 1,
          "0049 Windows mailbox takes precedence");

    pointer_fresh(CBF_AUXBIOS | CBF_C2H);
    plat_mouse_abs(640, 640, 0, 0, 0);
    rdcu_kq_poll();
    plat_mouse_abs(768, 576, 0, 0, 1);
    rdcu_kq_poll();
    check(blk.c2_head && blk.c2q[blk.c2_head - 1][1] == 2 &&
          blk.c2q[blk.c2_head - 1][2] == 1, "0049 USB 1024-step relative sink");
    plat_mouse(0, 0, 0, 0, 1);
    seq = blk.c2_head;
    plat_mouse_abs(1280, 1280, 0, 0, 1);
    rdcu_kq_poll();
    check(blk.c2_head == seq, "0049 USB format change rebases");

    pointer_fresh(CBF_AUXBIOS | CBF_C2H);
    blk.c2_head = 7;
    plat_mouse(12, 4, 0, 0, 0);
    plat_mouse_abs(640, 640, 0, 0, 1);
    blk.c2_tail = 1;
    rdcu_kq_poll();
    check(blk.c2_head == 0 && blk.c2q[7][0] == 9 &&
          !blk.c2q[7][1] && !blk.c2q[7][2],
          "0049 USB format change drops packet remainder and keeps held state");

    pointer_fresh(CBF_MBOX);
    report(1, 99, 0, 0, 1, 0);
    report(2, 25, 0, 0, 1, 0);
    for (i = 3; i <= 5; ++i) report(i, 1, -1, 0, 4, 0);
    check(pointer.count == 4 && pointer.tail == 1, "0049 stalled ring drops oldest");
    rdcu_kq_poll();
    check(blk.mb_dx == 28 && blk.mb_dy == -3 && pointer.overruns == 1 &&
          pointer.gaps == 1 && !pointer.count && blk.mb_btn == 4,
          "0049 overfill publishes surviving deltas and held state");

    report(5, 1, -1, 0, 4, 0);
    pointer.ring_overrun = 1;
    rdcu_kq_poll();
    check(pointer.ring_overrun && pointer.overruns == 1,
          "0049 ring gap remains pending through a retry");
    report(6, 0, 0, 0, 0, PTR_OVERRUN);
    rdcu_kq_poll();
    check(pointer.overruns == 3 && !pointer.ring_overrun && !blk.mb_btn,
          "0049 producer and pending ring overrun accounted separately");

    pointer_fresh(CBF_MBOX);
    report(1, 50, 60, 2, 1, 0);
    pointer.route_generation++;
    pointer.held_only = pointer.count;
    rdcu_kq_poll();
    check(blk.mb_btn == 1 && pointer.winhid_held == 1 && blk.mb_seq == 1 &&
          !blk.mb_flags && !blk.mb_dx && !blk.mb_dy && !blk.mb_dz,
          "0049 old reader down updates held state without a press latch");
    report(2, 50, 60, 2, 0, 0);
    pointer.held_only = pointer.count;
    report(3, 3, 4, 1, 0, 0);
    blk.wheel_ctl = 1;
    rdcu_kq_poll();
    check(blk.mb_dx == 3 && blk.mb_dy == 4 && blk.mb_dz == 1 &&
          !blk.mb_flags && !blk.mb_btn && !pointer.held_only && !pointer.gaps,
          "0049 old reader down/up does not become a click");

    pointer_fresh(CBF_AUXBIOS | CBF_C2H);
    plat_mouse_abs(640, 640, 0, 0, 0);
    pointer.route_generation++;
    plat_mouse_abs(1280, 1280, 0, 0, 0);
    rdcu_kq_poll();
    check(!blk.c2_head, "0049 generation change rebases USB tablet");

    pointer_fresh(CBF_MBOX);
    pointer.bios_held = 0x10;
    report(0x7fffffffUL, 0, 0, 0, 1, 0);
    report(0xfffffffeUL, 0, 0, 0, 2, 0);
    report(0xffffffffUL, 0, 0, 0, 3, 0);
    report(0, 0, 0, 0, 0, 0);
    rdcu_kq_poll();
    check(pointer.gaps == 2 && !pointer.rejected_sequence && blk.mb_btn == 0x10 &&
          (blk.mb_flags & 0x34) == 0x34, "0049 wrap to zero and BIOS held merge");
    report(0, 0, 0, 0, 0, 0);
    rdcu_kq_poll();
    check(!pointer.rejected_sequence, "0049 retry of wrapped sequence zero");
    report(1, 0, 0, 0, 1, 0);
    rdcu_kq_poll();
    pointer.slot.live = pointer.winhid_held = 0;
    rdcu_kq_poll();
    check(blk.mb_btn == 0x10, "0049 retirement retains a distinct BIOS hold");
    pointer.slot.live = 1;
    pointer.slot.token++;
    report(1, 1, 0, 0, 0, 0);
    rdcu_kq_poll();
    check(pointer.gaps == 2 && blk.mb_dx == 1,
          "0049 new token starts with virtual predecessor zero");

    pointer_fresh(CBF_MBOX);
    st64 = 2;
    kq2_head = KQ2LEN - KQ_RESERVE;
    blk.kq_head = WIN_KQLEN - 1;
    rdcu_kq_poll();
    plat_mouse(0, 0, 1, 0, 0);
    rdcu_kq_poll();
    check(kq2_head == KQ2LEN - KQ_RESERVE, "0049 wheel groups leave key-release reserve");

    pointer_fresh(CBF_WINMBOX);
    for (i = 1; i <= 256; ++i) {
        report(i, i == 1 ? 3 : 0, 0, 0, i == 1 ? 1 : 0, 0);
        rdcu_kq_poll();
    }
    check(!blk.mb_seq && !blk.mb_btn && blk.mb_dx == 3 && (blk.mb_flags & 0x10),
          "0049 sequence aliases after 256 publications with motion and press pending");

    check(sizeof(struct ptr_report) == RDCU_PTR_REPORT_BYTES &&
          offsetof(struct ptr_report, dx) == RDCU_PTR_REPORT_DX &&
          offsetof(struct ptr_report, dy) == RDCU_PTR_REPORT_DY &&
          offsetof(struct ptr_report, x) == RDCU_PTR_REPORT_ABSX &&
          offsetof(struct ptr_report, y) == RDCU_PTR_REPORT_ABSY &&
          offsetof(struct ptr_report, wheel) == RDCU_PTR_REPORT_WHEEL &&
          offsetof(struct ptr_report, buttons) == RDCU_PTR_REPORT_BUTTONS &&
          offsetof(struct ptr_report, source) == RDCU_PTR_REPORT_ID &&
          offsetof(struct ptr_report, flags) == RDCU_PTR_REPORT_FLAGS &&
          offsetof(struct ptr_report, seq) == RDCU_PTR_REPORT_SEQ &&
          PTR_ABSOLUTE == RDCU_PTR_REPORT_F_ABS && PTR_OVERRUN == RDCU_PTR_REPORT_F_OVERRUN,
          "0049 wire layout");
}

static void image_route_cases(void)
{
    pointer_fresh(CBF_MBOX);
    rdcu_opts = OPT_NOHID;
    report(1, 3, -2, 0, 1, 0);
    rdcu_kq_poll(); /* the /NOHID timer gate is hidhostmodel.c's */
    check(!pointer.count && blk.mb_dx == 3 && blk.mb_dy == -2 &&
          blk.mb_btn == 1 && (blk.mb_flags & 0x10),
          "0049 unregistered USB HID timer publishes external pointer");

    pointer_fresh(CBF_MBOX);
    rdcu_opts = OPT_NOKBC;
    blk.wheel_ctl = 1;
    report(1, 3, -2, 2, 1, 0);
    rdcu_kq_poll();
    check(!pointer.count && blk.mb_dx == 3 && blk.mb_dy == -2 &&
          blk.mb_dz == 2 && !commands && !taken,
          "0049 NOKBC timer publishes software pointer only");

    pointer_fresh(CBF_AUXBIOS);
    pointer.aux_committed = 1;
    pointer.route = RDCU_PTR_ROUTE_COMBINED_SOFTWARE;
    imr1 = imr2 = irr2 = isr2 = 0;
    blk.kq[0] = 0xD309;
    blk.kq[1] = 0xD29E;
    blk.kq_head = 2;
    st64 = 0x21;
    polls(8, 55);
    check(!taken && !commands && st64 == 0x21 && blk.kq_tail == 1,
          "0049 committed AUX leaves an unread peer byte and discards old D3h");
    st64 = 0;                          /* the peer has read the AUX byte */
    rdcu_kq_poll();
    check(!taken && commands == 1 && sent == 1 && last_cmd == 0xD2 &&
          last_data == 0x9E && blk.kq_tail == 2,
          "0049 committed AUX preserves queued D2h service");
}

static void standalone_wheel_cases(void)
{
    pointer_fresh(CBF_AUXWIN | CBF_WHEEL4);
    plat_mouse(0, 0, 2, 0, 0);
    check(!blk.kq_head && !kq2_head, "0049 standalone wheel waits for poll");
    rdcu_kq_poll();
    check(blk.kq_head == 4 && blk.kq[0] == 0xD308 && blk.kq[1] == 0xD300 &&
          blk.kq[2] == 0xD300 && blk.kq[3] == 0xD3FE,
          "0049 standalone wheel-only report makes one AUX packet");

    pointer_fresh(CBF_MBOX | CBF_AUXBIOS | CBF_WHEEL4);
    blk.kq_head = WIN_KQLEN - 1;
    kq2_head = KQ2LEN - KQ_RESERVE;
    plat_mouse(0, 0, -9, 0, 0);
    rdcu_kq_poll();
    check(kq2_head == KQ2LEN - KQ_RESERVE,
          "0049 standalone wheel leaves the key-release reserve free");
    blk.kq_head = blk.kq_tail = 0;
    kq2_head = kq2_tail = 0;
    blk.wheel_ctl = 1;
    plat_mouse(0, 0, 1, 0, 0);
    rdcu_kq_poll();
    check(blk.mb_dz == 1, "0049 software wheel gets new notches after a policy change");
    check(blk.kq_head == 8 && blk.kq[3] == 0xD307 && blk.kq[7] == 0xD302,
          "0049 standalone wheel retries all unsent notches on poll");
    rdcu_kq_poll();
    check(blk.kq_head == 8, "0049 standalone wheel has no replay");

    pointer_fresh(CBF_AUXWIN | CBF_WHEEL4);
    plat_mouse(3, -2, 1, 0, 0);
    rdcu_kq_poll();
    check(blk.kq_head == 4 && blk.kq[0] == 0xD308 && blk.kq[1] == 0xD303 &&
          blk.kq[2] == 0xD302 && blk.kq[3] == 0xD3FF,
          "0049 standalone AUX motion and wheel share one packet");
}

static void standalone_button_cases(void)
{
    static const u16 flags[] = {CBF_AUXWIN | CBF_WHEEL4, CBF_AUXWIN,
                                CBF_AUXBIOS | CBF_C2H};
    unsigned i;

    for (i = 0; i < sizeof(flags) / sizeof(flags[0]); ++i) {
        int size = i == 0 ? 4 : 3;
        pointer_fresh(flags[i]);
        plat_mouse(0, 0, 0, 0, 1);
        plat_mouse(0, 0, 0, 0, 0);
        rdcu_kq_poll();
        if (i == 2)
            check(blk.c2_head == 2 && blk.c2q[0][0] == 9 && blk.c2q[1][0] == 8,
                  "0049 C2 direct preserves same-poll click");
        else
            check(blk.kq_head == 2 * size && blk.kq[0] == 0xD309 &&
                  blk.kq[size] == 0xD308, "0049 physical AUX preserves same-poll click");
    }

    pointer_fresh(CBF_AUXWIN | CBF_WHEEL4);
    plat_mouse(5, 0, 0, 0, 0);
    plat_mouse(0, 0, 0, 0, 1);
    check(blk.kq_head == 8 && blk.kq[0] == 0xD308 && blk.kq[1] == 0xD305 &&
          blk.kq[4] == 0xD309 && blk.kq[5] == 0xD300,
          "0049 pending motion keeps previous USB buttons before an edge");

    pointer_fresh(CBF_AUXBIOS);
    plat_mouse(0, 0, 0, 0, 1);
    blk.kq_head = WIN_KQLEN - 1;
    kq2_head = KQ2LEN - KQ_RESERVE;
    plat_mouse(6, 0, 0, 0, 0);
    blk.c2_head = C2QLEN - 1;
    blk.flags |= CBF_C2H;
    rdcu_kq_poll();
    check(packet_buttons == 1, "0049 rebase retains the last sent buttons while blocked");
    blk.c2_head = 0;
    plat_mouse(2, 0, 0, 0, 0);
    check(blk.c2_head == 2 && blk.c2q[0][0] == 8 &&
          !blk.c2q[0][1] && !blk.c2q[0][2],
          "0049 C207h enable rebases an unsent release to zero motion");
    rdcu_kq_poll();
    check(blk.c2_head == 2 && blk.c2q[1][0] == 8 && blk.c2q[1][1] == 2,
          "0049 C207h rebase publishes once before fresh motion");
}

static void external_wheel_cases(void)
{
    pointer_fresh(CBF_AUXWIN | CBF_WHEEL4);
    report(1, 0, 0, 2, 0, 0);
    rdcu_kq_poll();
    check(blk.kq_head == 0 && kq2_head == 0,
          "0058 external-only wheel makes no keys and no D3h packet");

    pointer_fresh(CBF_AUXWIN | CBF_WHEEL4);
    blk.wheel_ctl = 1;
    report(1, 0, 0, -2, 0, 0);
    plat_mouse(0, 0, 2, 0, 0);
    rdcu_kq_poll();
    check(blk.kq_head == 4 && blk.kq[0] == 0xD308 && blk.kq[3] == 0xD3FE &&
          !blk.mb_dz, "0049 opposite external wheel cannot cancel the physical USB wheel");
}

/* record 0003, section 6.11: back and forward as Alt+Left and Alt+Right. The keys are the
   D2h entries; a side button also makes the packet it made before, which is left aside. */
static int typed(u8 *to)
{
    int i, n = 0;

    for (i = 0; i < blk.kq_head; i++)
        if ((blk.kq[i] >> 8) == 0xD2) to[n++] = (u8)blk.kq[i];
    return n;
}

static void side_button_cases(void)
{
    static const u8 back[6] = { 0x38, 0xE0, 0x4B, 0xE0, 0xCB, 0xB8 };
    static const u8 forward[6] = { 0x38, 0xE0, 0x4D, 0xE0, 0xCD, 0xB8 };
    u8 k[WIN_KQLEN];
    int old;

    for (old = 0; old < 2; old++) {             /* the pointer block, then the 0.8 path */
        pointer_fresh(CBF_AUXBIOS);
        if (old) rdcu_ptr_init(0);
        plat_mouse(0, 0, 0, 0, 8);
        check(typed(k) == 6 && !memcmp(k, back, 6), "0003 back is typed as Alt+Left");
        plat_mouse(0, 0, 0, 0, 8);
        check(typed(k) == 6, "0003 a held side button types nothing more");
        pointer_fresh(CBF_AUXBIOS);
        if (old) rdcu_ptr_init(0);
        plat_mouse(0, 0, 0, 0, 16);
        check(typed(k) == 6 && !memcmp(k, forward, 6), "0003 forward is typed as Alt+Right");

        pointer_fresh(CBF_MBOX | CBF_WINMBOX);
        if (old) rdcu_ptr_init(0);
        plat_mouse(0, 0, 0, 0, 8);
        check(typed(k) == 0, "0003 the Windows 3.x driver types its own");

        pointer_fresh(CBF_MBOX);
        if (old) rdcu_ptr_init(0);
        blk.wheel_ctl = 1;
        plat_mouse(0, 0, 0, 0, 16);
        check(typed(k) == 0, "0003 a wheel reader gets no side keys");
    }
}

/* section 6.11: keys the user holds, and a queue without room */
static void side_start(int old)
{
    pointer_fresh(CBF_AUXBIOS);
    if (old) rdcu_ptr_init(0);
    kb_held = kb_owed = side_n = 0;
    side_q = 0;
    kbflags = 0;
    st64 = 0;
}

/* the queue emptied by the shell, the keys' bytes so far forgotten */
static void taken_all(void)
{
    blk.kq_head = blk.kq_tail = 0;
    kq2_head = kq2_tail = 0;
    st64 = 0;
}

/* clicks without room, in the order made; the bytes read from both rings */
static void side_order(int old, int first)
{
    u8 want[18], k[18];
    int i, n = 0, dir;

    side_start(old);
    blk.flags = CBF_MBOX;
    st64 = 0x02;
    blk.kq_head = WIN_KQLEN - 1;
    kq2_head = KQ2LEN - 1 - KQ_RESERVE;
    for (i = 0; i < 3; i++) {
        dir = first ^ (i & 1);
        plat_mouse(0, 0, 0, 0, 8 << dir);
        plat_mouse(0, 0, 0, 0, 0);
        want[6 * i] = 0x38;
        want[6 * i + 1] = want[6 * i + 3] = 0xE0;
        want[6 * i + 2] = (u8)(dir ? 0x4D : 0x4B);
        want[6 * i + 4] = (u8)(dir ? 0xCD : 0xCB);
        want[6 * i + 5] = 0xB8;
    }
    check(side_n == 3, "0003 every click kept while there is no room");
    taken_all();
    st64 = 0x02;
    rdcu_kq_poll();
    for (i = blk.kq_tail; i != blk.kq_head && n < 18; i = (i + 1) % WIN_KQLEN)
        k[n++] = (u8)blk.kq[i];
    for (i = kq2_tail; i != kq2_head && n < 18; i = (i + 1) % KQ2LEN)
        k[n++] = (u8)kq2[i];
    check(n == 18 && !side_n && !memcmp(k, want, 18), "0003 typed whole, in the order clicked");
}

static void side_held_cases(void)
{
    static const u8 back[6] = { 0x38, 0xE0, 0x4B, 0xE0, 0xCB, 0xB8 };
    static const u8 bare[4] = { 0xE0, 0x4B, 0xE0, 0xCB };
    static const u8 alts[2][2] = { { 0x38, 0 }, { 0xE0, 0x38 } };
    static const u8 lefts[2][2] = { { 0x4B, 0 }, { 0xE0, 0x4B } };
    static const u8 others[3] = { 0x1D, 0x2A, 0x36 };          /* Ctrl, the two Shifts */
    u8 k[WIN_KQLEN], make[2], brk[2];
    int old, i, n;

    for (old = 0; old < 2; old++) {
        for (i = 0; i < 2; i++) {               /* left Alt, then right Alt */
            n = i + 1;
            memcpy(make, alts[i], 2);
            memcpy(brk, alts[i], 2);
            brk[i] |= 0x80;
            side_start(old);
            plat_key(make, n);
            taken_all();
            plat_mouse(0, 0, 0, 0, 8);
            check(typed(k) == 4 && !memcmp(k, bare, 4), "0003 a held Alt is neither made nor released");
            plat_key(brk, n);
            taken_all();
            plat_mouse(0, 0, 0, 0, 0);
            plat_mouse(0, 0, 0, 0, 8);
            check(typed(k) == 6 && !memcmp(k, back, 6), "0003 a released Alt is made again");

            memcpy(make, lefts[i], 2);          /* the keypad's Left, then the grey one */
            memcpy(brk, lefts[i], 2);
            brk[i] |= 0x80;
            side_start(old);
            plat_key(make, n);
            taken_all();
            plat_mouse(0, 0, 0, 0, 8);
            rdcu_kq_poll();
            check(typed(k) == 0, "0003 a held arrow is not touched, the click waits");
            plat_key(brk, n);
            taken_all();
            rdcu_kq_poll();
            check(typed(k) == 6 && !memcmp(k, back, 6), "0003 the click follows the arrow's release");
            taken_all();
            rdcu_kq_poll();
            check(typed(k) == 0, "0003 a waiting click is typed once");

            side_start(old);                    /* the other arrow held does not matter */
            plat_key(make, n);
            taken_all();
            plat_mouse(0, 0, 0, 0, 16);
            check(typed(k) == 6 && k[2] == 0x4D, "0003 forward beside a held Left");
        }
        for (i = 0; i < 3; i++) {
            side_start(old);
            plat_key(&others[i], 1);
            taken_all();
            plat_mouse(0, 0, 0, 0, 8);
            check(typed(k) == 6 && !memcmp(k, back, 6), "0003 Ctrl and Shift held are left alone");
        }

        /* Alt down on the PC's own keyboard: the BIOS's flag */
        side_start(old);
        kbflags = 0x08;
        plat_mouse(0, 0, 0, 0, 8);
        check(typed(k) == 4 && !memcmp(k, bare, 4), "0003 the BIOS's Alt is left held");
        side_start(old);                        /* a release still on its way: not known */
        kbflags = 0x08;
        st64 = 0x01;
        plat_mouse(0, 0, 0, 0, 8);
        check(typed(k) == 0, "0003 a byte in the controller: the BIOS's flag not trusted");
        st64 = 0;
        blk.kq_head = 1;
        blk.kq[0] = 0xD2B8;
        rdcu_kq_poll();
        check(blk.kq_head == 1 && side_n == 1, "0003 a byte queued: the click waits");
        taken_all();
        kbflags = 0;
        rdcu_kq_poll();
        check(typed(k) == 6 && !memcmp(k, back, 6), "0003 then typed whole");

        /* room for the sequence and the reserve, to the byte */
        for (i = 0; i < 2; i++) {
            side_start(old);
            blk.flags = CBF_MBOX;               /* no packets beside the keys */
            st64 = 0x02;                        /* nothing leaves */
            blk.kq_head = WIN_KQLEN - 2;       /* the block full: two entries stay free */
            kq2_head = (u16)(KQ2LEN - 1 - KQ_RESERVE - 5 - i);
            n = kq_space();
            plat_mouse(0, 0, 0, 0, 8);
            if (i == 0)
                check(n == KQ_RESERVE + 5 && kq_space() == n && side_n == 1,
                      "0003 one byte short: nothing of the click goes in");
            else
                check(n == KQ_RESERVE + 6 && kq_space() == KQ_RESERVE && !side_n,
                      "0003 the click fits and leaves the reserve");
        }
        side_order(old, 0);
        side_order(old, 1);

        /* a byte of the PC's own keyboard not yet read by the BIOS may be Alt's make */
        side_start(old);
        st64 = 0x01;
        plat_mouse(0, 0, 0, 0, 8);
        check(typed(k) == 0, "0003 an unread keyboard byte: the click waits");
        taken_all();
        kbflags = 0x08;                         /* it was Alt */
        rdcu_kq_poll();
        check(typed(k) == 4 && !memcmp(k, bare, 4), "0003 then the arrow alone");

        /* a press the full queue refused was never given to DOS */
        side_start(old);
        blk.kq_head = WIN_KQLEN - 1;
        kq2_head = KQ2LEN - 1 - KQ_RESERVE;
        st64 = 0x02;
        plat_key(lefts[1], 2);
        check(!kb_held, "0003 a refused press is not held");
        taken_all();
        plat_mouse(0, 0, 0, 0, 8);
        check(typed(k) == 6 && !memcmp(k, back, 6), "0003 and does not hold up a click");

        /* a refused release: DOS has the key down until it is given again */
        for (i = 0; i < 4; i++) {
            const u8 *key = i < 2 ? alts[i] : lefts[i - 2];

            n = (i & 1) + 1;
            side_start(old);
            plat_key(key, n);
            blk.kq_head = WIN_KQLEN - 1;
            blk.kq_tail = 0;
            kq2_head = KQ2LEN - 1;
            kq2_tail = 0;
            st64 = 0x02;
            memcpy(brk, key, 2);
            brk[n - 1] |= 0x80;
            plat_key(brk, n);
            rdcu_kq_poll();
            check(kb_held && kb_owed == kb_held, "0003 a refused release is still held, and owed");
            taken_all();
            st64 = 0x02;
            rdcu_kq_poll();
            check(!kb_held && !kb_owed &&
                  (blk.kq_head + WIN_KQLEN - blk.kq_tail) % WIN_KQLEN == n &&
                  (u8)blk.kq[(blk.kq_head + WIN_KQLEN - 1) % WIN_KQLEN] == brk[n - 1],
                  "0003 the owed release is given when room comes");
            taken_all();
            plat_mouse(0, 0, 0, 0, 0);
            plat_mouse(0, 0, 0, 0, 8);
            check(typed(k) == 6 && !memcmp(k, back, 6), "0003 and the next click is whole");
        }
        side_start(old);                        /* pressed again before it was given */
        plat_key(lefts[0], 1);
        kb_owed = kb_held;
        plat_key(lefts[0], 1);
        check(kb_held && !kb_owed, "0003 a new press ends the debt");

        side_start(old);                        /* a wheel reader arrives: the click dropped */
        blk.kq_head = WIN_KQLEN - 1;
        kq2_head = KQ2LEN - 1 - KQ_RESERVE;
        st64 = 0x02;
        plat_mouse(0, 0, 0, 0, 8);
        blk.wheel_ctl = 1;
        taken_all();
        rdcu_kq_poll();
        blk.wheel_ctl = 0;
        rdcu_kq_poll();
        check(typed(k) == 0, "0003 a click not typed before a wheel reader is dropped");
    }
    kb_held = kb_owed = side_n = 0;
    side_q = 0;
    kbflags = 0;
}

static void comparison_pointer_cases(void)
{
    pointer_fresh(CBF_MBOX);
    rdcu_ptr_init(0);
    plat_mouse(0, 0, 9, 0, 0);
    plat_mouse_abs(320, 640, 9, 0, 0);
    check(blk.kq_head + kq2_head == 96 && blk.mb_dz == 18 && (blk.mb_flags & 1) &&
          blk.mb_absx == 320 && blk.mb_absy == 640,
          "0.8 wheel keys cap each report and the mailbox receives all notches");
    rdcu_kq_poll();
    check(blk.kq_head + kq2_head == 96 && blk.mb_dz == 18, "0.8 poll does not repeat wheel");
    blk.wheel_ctl = 1;
    plat_mouse(0, 0, -2, 0, 0);
    check(blk.kq_head + kq2_head == 96 && blk.mb_dz == 16, "0.8 wheel reader disables only keys");

    pointer_fresh(CBF_MBOX);
    rdcu_ptr_init(0);
    blk.ps2_btn = blk.mb_btn = 1;
    plat_mouse(0, 0, 0, 0, 1);
    plat_mouse(0, 0, 0, 0, 0);
    check(blk.mb_btn == 1 && (blk.mb_flags & 0x10),
          "0.8 USB press latch is independent of a BIOS-held button");
    blk.ps2_btn = 2;
    plat_mouse(1, 0, 0, 0, 0);
    check(blk.mb_btn == 2 && !(blk.mb_flags & 0x20),
          "0.8 BIOS held state does not latch a USB press");
}

/* Record 0049, section 5.3.1. Model the peer's USB contribution on
   acceptance, comparing it to the USB snapshot expected for this packet. */
/* /NOKBC with a USB mouse or tablet: the mailbox INT 33h reads gets the pointer, and nothing
   is queued for the keyboard controller, for the BIOS's handler or written to a port */
static void nokbc_quiet(const char *what)
{
    polls(12, 55);
    check(!commands && !sent && !taken && !status_reads && !blk.kq_head && !blk.c2_head && !kq2_head, what);
}

static void nokbc_cases(void)
{
    static const u16 sinks[] = {CBF_MBOX, CBF_MBOX | CBF_AUXBIOS, CBF_MBOX | CBF_AUXBIOS | CBF_C2H,
                                CBF_AUXBIOS, CBF_AUXWIN | CBF_WHEEL4, CBF_AUXBIOS | CBF_C2H, CBF_WINMBOX};
    int i, block;

    for (block = 0; block < 2; block++) {       /* the pointer block, then record 0003's own path */
        for (i = 0; i < (int)(sizeof(sinks) / sizeof(sinks[0])); i++) {
            int mbox = (sinks[i] & (CBF_MBOX | CBF_WINMBOX)) != 0;

            pointer_fresh(sinks[i]);
            if (!block) rdcu_ptr_init(0);
            if (!block && !(sinks[i] & CBF_MBOX)) mbox = 0;
            rdcu_opts = OPT_NOKBC;
            status_reads = 0;
            st64 = 0;
            plat_mouse(5, -3, 1, 0, 1);
            rdcu_kq_poll();
            if (mbox)
                check(blk.mb_dx == 5 && blk.mb_dy == -3 && (blk.mb_btn & 1) && blk.mb_seq,
                      "NOKBC: the mailbox takes a USB mouse's motion and button");
            plat_mouse(2, 1, -1, 0, 0x19);      /* back and forward: keys, so none */
            rdcu_kq_poll();
            if (mbox)
                check(blk.mb_dx == 7 && blk.mb_dy == -2, "NOKBC: each motion once");
            nokbc_quiet("NOKBC: a USB mouse reaches no keyboard controller");

            pointer_fresh(sinks[i]);
            if (!block) rdcu_ptr_init(0);
            rdcu_opts = OPT_NOKBC;
            status_reads = 0;
            st64 = 0;
            plat_mouse_abs(640, 1280, 1, 0, 1);
            rdcu_kq_poll();
            if (mbox && (block || (sinks[i] & CBF_MBOX)))
                check(blk.mb_absx == 640 && blk.mb_absy == 1280 && (blk.mb_flags & 1),
                      "NOKBC: the mailbox takes a tablet's position");
            plat_mouse_abs(1280, 640, -1, 0, 0);
            rdcu_kq_poll();
            nokbc_quiet("NOKBC: a tablet reaches no keyboard controller");
        }
        pointer_fresh(CBF_MBOX);
        if (!block) rdcu_ptr_init(0);
        rdcu_opts = OPT_NOKBC;
            status_reads = 0;
        blk.wheel_ctl = 1;
        plat_mouse(0, 0, 3, 0, 0);
        rdcu_kq_poll();
        check(blk.mb_dz == 3, "NOKBC: the wheel read through INT 33h");
        nokbc_quiet("NOKBC: the software wheel writes nothing");
    }
    pointer_fresh(CBF_AUXBIOS);
    pointer.route = RDCU_PTR_ROUTE_RELAY_LIVE;
    rdcu_opts = OPT_NOKBC;
            status_reads = 0;
    plat_mouse(9, 9, 0, 0, 1);
    rdcu_kq_poll();
    nokbc_quiet("NOKBC: the relay gets no packet");
}

static void relay_packet(u8 usb_held, u8 status, u8 x, u8 y, const char *what)
{
    u8 tail = blk.c2_tail;
    if (tail == blk.c2_head) {
        check(0, what);
        return;
    }
    check((blk.c2q[tail][0] & 7) == usb_held &&
          (blk.c2q[tail][0] & 0xF8) == status &&
          blk.c2q[tail][1] == x && blk.c2q[tail][2] == y &&
          blk.c2q[tail][3] == 0, what);
    blk.c2_tail = (tail + 1) % C2QLEN;
}

static void relay_cases(void)
{
    int i;

    pointer_fresh(CBF_AUXBIOS | CBF_WHEEL4);
    pointer.aux_committed = 1;
    pointer.route = RDCU_PTR_ROUTE_COMBINED_SOFTWARE;
    plat_mouse(11, 12, 0, 0, 1);
    rdcu_kq_poll();
    check(!blk.c2_head && !blk.kq_head && !kq2_head,
          "0049 combined software fences both packet destinations");

    pointer.route = RDCU_PTR_ROUTE_COMBINED_BIOS_CLAIMED;
    pointer.relay_serial[0] = 1;
    plat_mouse(13, 14, 0, 0, 0x15);
    rdcu_kq_poll();
    {
        /* the forward button is typed (record 0003, section 6.11); no packet goes out */
        u8 k[WIN_KQLEN];
        int n = typed(k);

        check(!blk.c2_head && !kq2_head && n == 6 && n == blk.kq_head && k[2] == 0x4D &&
              k[5] == 0xB8, "0049 a BIOS claim alone fences both packet destinations");
        blk.kq_head = blk.kq_tail = 0;
    }

    pointer.route = RDCU_PTR_ROUTE_RELAY_LIVE;
    blk.wheel_ctl = 1;
    /* The shell has queued the initial sample for this serial. */
    blk.c2q[0][0] = 0x0D;
    blk.c2_head = 1;
    blk.c2q[1][3] = 0xCC;
    rdcu_kq_poll();
    plat_mouse(0, 0, 2, 0, 0x15);
    rdcu_kq_poll();
    check(blk.c2_head == 1 && !blk.kq_head && !kq2_head && !blk.mb_dz,
          "0049 relay start has one initial sample and no wheel packet");
    relay_packet(5, 8, 0, 0, "0049 shell initial sample has full USB buttons");

    report(1, 98, 87, 0, 2, 0);
    rdcu_kq_poll();
    check(blk.c2_head == blk.c2_tail && !pointer.count && pointer.winhid_held == 2,
          "0049 winhid report is consumed separately from relay");
    pointer.bios_held = 2;
    plat_mouse(-7, 9, 3, 0, 0x15);
    check(blk.c2_head == blk.c2_tail, "0049 relay publishes at poll");
    rdcu_kq_poll();
    relay_packet(5, 0x38, (u8)-7, (u8)-9,
                 "0049 first relay motion uses USB-only hold and four BIOS fields");
    check(!blk.kq_head && !kq2_head && !blk.mb_dz,
          "0049 relay ignores wheel packet size and fences D3h");

    blk.wheel_ctl = 0;
    plat_mouse(0, 0, 1, 0, 0x15);
    rdcu_kq_poll();
    check(blk.c2_head == blk.c2_tail && blk.kq_head == 12 && blk.kq[1] == 0xD248,
          "0049 relay wheel follows the key policy once");
    rdcu_kq_poll();
    check(blk.kq_head == 12, "0049 relay wheel does not repeat");

    pointer_fresh(CBF_AUXBIOS | CBF_C2H);
    pointer.aux_committed = 1;
    pointer.route = RDCU_PTR_ROUTE_RELAY_LIVE;
    pointer.relay_serial[0] = 1;
    plat_mouse(8 * 255, -8 * 255, 0, 0, 3);
    rdcu_kq_poll();
    check(blk.c2_head == 7 && !blk.c2_tail,
          "0049 relay admits seven packets and retains the remainder");
    for (i = 0; i < 7; ++i)
        relay_packet(3, 8, 255, 255, "0049 split motion has standard status and USB hold");
    rdcu_kq_poll();
    relay_packet(3, 8, 255, 255, "0049 relay retries pending motion at poll");
    rdcu_kq_poll();
    check(!blk.c2_head && !blk.c2_tail, "0049 relay wraps with no replay");

    plat_mouse(0, 0, 0, 0, 0);
    rdcu_kq_poll();
    relay_packet(0, 8, 0, 0, "0049 button-only release updates the peer USB hold");

    /* A press and a release between two polls reach the peer as two packets,
       and motion staged under the old buttons leaves with them. */
    plat_mouse(5, 0, 0, 0, 0);
    plat_mouse(0, 0, 0, 0, 1);
    plat_mouse(0, 0, 0, 0, 0);
    check(((blk.c2_head + C2QLEN - blk.c2_tail) % C2QLEN) == 3,
          "0049 relay sends each edge without waiting for the poll");
    rdcu_kq_poll();
    relay_packet(0, 8, 5, 0, "0049 relay motion before an edge keeps the old buttons");
    relay_packet(1, 8, 0, 0, "0049 relay press between polls is sent");
    relay_packet(0, 8, 0, 0, "0049 relay release between polls is sent");
    check(blk.c2_head == blk.c2_tail, "0049 relay edges leave no extra packet");
    blk.c2_head = blk.c2_tail = 1; /* the queue as the cases below expect it */

    blk.c2_head = 0; /* full with tail at 1 */
    plat_mouse(21, 19, 0, 0, 4);
    rdcu_kq_poll();
    pointer.relay_serial[1] = 1;
    blk.c2_head = blk.c2_tail = 0; /* shell replaces the queue */
    rdcu_kq_poll();
    check(!blk.c2_head, "0049 serial change drops stale pending motion");
    plat_mouse(3, -4, 0, 0, 4);
    rdcu_kq_poll();
    relay_packet(4, 8, 3, 4, "0049 new serial carries current held state with fresh motion");

    plat_mouse_abs(640, 640, 0, 0, 4);
    rdcu_kq_poll();
    pointer.relay_serial[2] = 1;
    rdcu_kq_poll();
    plat_mouse_abs(1280, 1280, 0, 0, 4);
    rdcu_kq_poll();
    check(blk.c2_head == blk.c2_tail, "0049 serial change rebases the relay tablet");
    plat_mouse_abs(1216, 1408, 0, 0, 4);
    rdcu_kq_poll();
    relay_packet(4, 0x38, (u8)-1, (u8)-2,
                 "0049 next tablet report uses the new relative baseline");

    blk.c2_head = (blk.c2_tail + C2QLEN - 1) % C2QLEN;
    plat_mouse(33, 44, 0, 0, 4);
    rdcu_kq_poll();
    pointer.route = RDCU_PTR_ROUTE_WINDOWS_READER_OWNED;
    blk.flags |= CBF_WINMBOX;
    blk.c2_head = blk.c2_tail = 0;
    plat_mouse(2, 3, 0, 0, 4);
    rdcu_kq_poll();
    check(!blk.c2_head && !blk.kq_head && blk.mb_dx == 2 && blk.mb_dy == 3,
          "0049 Windows reader takeover fences pending relay packets");
}




/* an E0h and the byte after it: a long run of pairs leaves two entries of the block free, and
   no byte of ours goes while the BIOS holds a prefix of the PC's own */
static void prefix_cases(void)
{
    static const u8 brk[6] = { 0xE1, 0x1D, 0x45, 0xE1, 0x9D, 0xC5 };
    static const u8 up[4] = { 0xE0, 0x48, 0xE0, 0xC8 };
    int i, used;

    fresh();
    blk.kbc_hold = 1;
    for (i = 0; i < 12; i++) plat_key(up, 4);
    used = (blk.kq_head - blk.kq_tail + WIN_KQLEN) % WIN_KQLEN;
    check(used <= WIN_KQLEN - 2, "two entries of the block left free");
    /* the entry kept free takes no room from a release: the two rings hold what they held */
    fresh();
    blk.kq_tail = blk.kq_head;
    check(kq_space() == 255 + WIN_KQLEN - 1, "one byte less room than before the free entry");
    blk.kbc_hold = 0;
    /* the Pause key goes as its own six bytes, the BIOS holding its E1h between them */
    fresh();
    blk.kq_tail = blk.kq_head;
    st64 = 0;
    kbflags3 = 1;
    sent = 0;
    plat_key(brk, 6);
    polls(8, 1);
    for (i = 0; i < 6; i++)             /* the six, in their order, to the keyboard's output */
        check(blk.kq[(blk.kq_tail + WIN_KQLEN - 6 + i) % WIN_KQLEN] == (0xD200 | brk[i]),
              "a USB Pause's bytes changed");
    check(sent == 6 && blk.kq_head == blk.kq_tail && last_data == 0xC5, "a USB Pause held back");
    kbflags3 = 0;
    fresh();
    kbflags3 = 2;
    plat_key(up + 1, 1);
    check(blk.kq_head != blk.kq_tail, "a byte sent into the PC's prefix");
    st64 = 0;
    polls(8, 300);
    check(!(kbflags3 & 2) && blk.kq_head == blk.kq_tail, "a stale prefix holds the queue for good");
    /* the take-back: for a byte of the keyboard, not for an auxiliary one */
    fresh();
    blk.kq_tail = blk.kq_head = 1;
    blk.kq_e0 = 0xE0;
    kbflags3 = 2;
    st64 = 0x21;
    polls(1, 1);
    check((kbflags3 & 2) && blk.kq_tail == 1, "an auxiliary byte takes the prefix back");
    st64 = 0x01;
    polls(1, 1);
    check(!(kbflags3 & 2) && blk.kq_tail == 0, "a keyboard byte waits and the prefix stays");
    blk.kq_head = 1;                    /* the entry the tail went back to is the E0h */
    blk.kq[0] = 0xD2E0;
    st64 = 0;
    polls(1, 1);
    check(last_data == 0xE0 && blk.kq_tail == 1, "the E0h taken back is not sent again");
    /* a byte that comes after the first look at the status: no command is written over it,
       and where an E0h of ours is open it is taken back */
    fresh();
    blk.kq_tail = blk.kq_head;
    st64 = 0;
    kbflags3 = 0;
    plat_key(up + 1, 0);
    blk.kq[blk.kq_head] = 0xD21E;
    blk.kq_head = (u8)((blk.kq_head + 1) % WIN_KQLEN);
    commands = 0;
    arrive_after = 1;
    polls(1, 1);
    check(commands == 0 && blk.kq_head != blk.kq_tail, "a command written over a byte just come");
    fresh();
    blk.kq_tail = 1;
    blk.kq_head = 2;
    blk.kq[1] = 0xD248;
    blk.kq_e0 = 0xE0;
    kbflags3 = 2;
    st64 = 0;
    commands = 0;
    arrive_after = 1;
    polls(1, 1);
    check(commands == 0 && !(kbflags3 & 2) && blk.kq_tail == 0,
          "a byte just come takes the prefix of ours");
    arrive_after = 0;
    /* a prefix that went, the queue emptied elsewhere (the shell's drain): the next
       prefix has its own half second */
    fresh();
    st64 = 0;
    kbflags3 = 2;
    plat_key(up + 1, 1);
    blk.kq_tail = blk.kq_head;
    kbflags3 = 0;
    polls(1, 300);
    now += 600;
    kbflags3 = 2;
    plat_key(up + 1, 1);
    check((kbflags3 & 2) && blk.kq_head != blk.kq_tail, "a new prefix dropped by an older one's time");
    /* nor where the drain did not look for long, and saw neither go nor come */
    now += 600;
    plat_key(up + 1, 1);
    check((kbflags3 & 2) != 0, "a prefix dropped after a gap with no look at it");
    kbflags3 = 0;
}


/* record 0003, change 8: the room of the BIOS's buffer */
/* a queue that nothing leaves, filled with presses: the releases of sixteen keys of two
   bytes each still go in (record 0003, section 6.7), a figure written out here and not
   taken from the driver */
static void reserve_cases(void)
{
    u8 press[1] = { 0x1E }, grey[2] = { 0xE0, 0xCB };
    u32 full, i, opts = rdcu_opts;
    rdcu_opts = 0;
    fresh();
    st64 = 0x02;
    full = rdcu_kqst.full;
    for (i = 0; i < 4 * (WIN_KQLEN + KQ2LEN) && rdcu_kqst.full == full; i++) plat_key(press, 1);
    check(rdcu_kqst.full == full + 1 && kq_space() == 32, "a press leaves 32 bytes for releases");
    for (i = 0; i < 16; i++) plat_key(grey, 2);
    check(rdcu_kqst.full == full + 1 && kq_space() == 0, "the releases of sixteen keys go into a full queue");
    rdcu_opts = opts;
}

static void room_cases(void)
{
    u32 read;
    fresh();
    biosw[0x1A / 2] = biosw[0x1C / 2] = 0x24;
    biosw[0x80 / 2] = 0x1E;
    biosw[0x82 / 2] = 0x3E;
    check(rdcu_kq_room(&read) == 15 && read == 0x24, "room: an empty buffer takes 15");
    biosw[0x1C / 2] = 0x22;
    check(rdcu_kq_room(&read) == 0, "room: a full one none");
    biosw[0x1C / 2] = 0x1E;
    check(rdcu_kq_room(&read) == 2, "room: around its end");
    biosw[0x1C / 2] = 0x24;
    blk.kq_tail = 0;
    blk.kq_head = 3;
    check(rdcu_kq_room(&read) == 12, "room: less what is on its way");
    blk.kq_head = 0;
    biosw[0x80 / 2] = biosw[0x82 / 2] = 0;
    check(rdcu_kq_room(&read) == 15, "room: a BIOS that keeps no bounds");
    biosw[0x80 / 2] = 0x40;
    biosw[0x82 / 2] = 0x80;
    biosw[0x1A / 2] = biosw[0x1C / 2] = 0x44;
    check(rdcu_kq_room(&read) == 31, "room: a larger buffer");
    biosw[0x1C / 2] = 0x20;
    check(rdcu_kq_room(&read) == 0, "room: a pointer outside it");
}

int main(void)
{
    static const u8 k = 0x1E;
    static const u16 mouse_timeout[] = {0xD21E, 0xD308, 0xD301, 0xD302, 0xD29E};
    static const u16 key_timeout[] = {0xD21E, 0xD308, 0xD29E, 0xD301, 0xD302};
    int i;

    mixed_timeout(mouse_timeout, "mixed queue: D3h timeout on mouse dx");
    mixed_timeout(key_timeout, "mixed queue: D2h timeout between mouse bytes");

    /* nobody reads it, IRQ 12 open and not asked for: read away after 300 ms, the key sent */
    fresh();
    polls(5, 55);
    check(taken == 0, "before 300 ms");
    polls(1, 55);
    check(taken == 1 && sent == 0, "after 300 ms");
    polls(1, 55);
    check(sent == 1 && last_cmd == 0xD2 && last_data == 0x9E, "the key after it");
    /* a second look in the same millisecond, an even one: the wait has not begun */
    now = (now + 1) & ~1UL;
    fresh();
    check((now & 1) == 0, "an even millisecond");
    rdcu_kq_poll();
    rdcu_kq_poll();
    check(taken == 0, "two looks in one even millisecond");
    polls(5, 55);
    check(taken == 0, "then 275 ms");
    /* IRQ 12 masked, or the cascade, with the request there: the same */
    for (i = 0; i < 2; i++) {
        fresh();
        if (i) imr1 = 0x04;
        else imr2 = 0x10;
        irr2 = 0x10;
        polls(6, 55);
        check(taken == 1, "masked");
    }
    /* IRQ 12 asked for at every look: never read away, however long */
    fresh();
    irr2 = 0x10;
    polls(400, 55);
    check(taken == 0 && sent == 0, "IRQ 12 requested");
    check(ocw2 == 0x0A, "the request register left to be read");
    /* ... and its handler interrupted by the timer */
    irr2 = 0;
    isr2 = 0x10;
    polls(400, 55);
    check(taken == 0 && sent == 0, "IRQ 12 in service");
    /* then nobody: 300 ms from there, not from the first look */
    isr2 = 0;
    polls(5, 55);
    check(taken == 0, "timed again");
    polls(1, 55);
    check(taken == 1, "timed again, past 300 ms");
    /* another line of the second 8259 is not its */
    fresh();
    irr2 = isr2 = 0xEF;
    polls(6, 55);
    check(taken == 1, "another line");
    /* the queue emptied by the shell between; a key minutes later meets a byte: timed from then */
    fresh();
    blk.kq_tail = blk.kq_head;
    st64 = 0;
    polls(3, 55);
    blk.kq_tail = blk.kq_head = 0;      /* the ring back where it was, so that only the empty queue tells */
    now += 120000UL;
    st64 = 0x21;
    plat_key(&k, 1);
    check(taken == 0, "the queue empty between");
    polls(5, 55);
    check(taken == 0, "the queue empty between, 275 ms");
    polls(1, 55);
    check(taken == 1, "the queue empty between, 330 ms");
    /* the queue never seen empty here, but the shell sent a byte: the controller was free */
    fresh();
    blk.kq_tail = blk.kq_head;
    now += 120000UL;
    plat_key(&k, 1);
    check(taken == 0, "the tail moved");
    polls(5, 55);
    check(taken == 0, "the tail moved, 275 ms");
    polls(1, 55);
    check(taken == 1, "the tail moved, 330 ms");
    /* while the BIOS talks to the pointing device nothing is timed */
    fresh();
    blk.kbc_hold = 1;
    polls(100, 55);
    check(taken == 0, "held");
    blk.kbc_hold = 0;
    polls(1, 55);
    check(taken == 0, "held, then one look");
    polls(6, 55);
    check(taken == 1, "held, then 330 ms");
    /* a keyboard's byte waiting is not the auxiliary device's */
    fresh();
    st64 = 0x01;
    polls(400, 55);
    check(taken == 0 && sent == 0, "a key waiting");
    command_timeout(0xD2, 0x9E);
    command_timeout(0xD3, 0xF5);
    pointer_cases();
    image_route_cases();
    standalone_wheel_cases();
    standalone_button_cases();
    external_wheel_cases();
    comparison_pointer_cases();
    side_button_cases();
    side_held_cases();
    relay_cases();
    prefix_cases();
    nokbc_cases();
    reserve_cases();
    room_cases();
    check(badport == 0, "no other port");
    printf("kqmodel: %u checks, %u failures\n", checks, failures);
    return failures != 0;
}
