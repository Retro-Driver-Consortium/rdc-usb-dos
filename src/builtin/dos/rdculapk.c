/* rdculapk.c - RDCULAP.BIN's side of the keyboard controller's part: rdc-winhid's
   controller layer set to read no keyboard byte and to write no command byte, and the
   block shared with the loader (design record 0058, sections 6 and 9). Written new in
   rdc-usb-dos. */
#include "rdculapk.h"

/* rdc-winhid's src/core/ps2/dos9x/kbc.c */
extern u8 kbc_no_capture, kbc_host_ccb;

#ifndef KBK_PTR
#define KBK_PTR(lin) ((volatile struct kbk_shared *)(lin))
#endif

static volatile struct kbk_shared *kbk;

void kbk_core_init(u32 shared_lin)
{
    kbk = KBK_PTR(shared_lin);
    kbc_no_capture = 1;
    kbc_host_ccb = kbk->ccb;
}

/* Before every step that turns the aux port on or resets the pad. */
int kbk_may_take(void)
{
    kbc_host_ccb = kbk->ccb;            /* 1606h reads it again */
    kbk->silent = 0;                    /* what is begun now may start the pad's reports */
    return !(kbk->state & (KBK_STOOD | KBK_TRIP | KBK_CLOSED)) && !kbk->spent;
}

void kbk_taken(void)
{
    kbk->taken++;
}

int kbk_stood_down(void)
{
    return kbk->state & KBK_STOOD;
}

/* Every write of kbc.c (rdculapo.h): said before it is made. */
void kbk_outb(u16 port, u8 v)
{
    kbk->wrote = 1;
    outb(port, v);
}

/* A failed setup that leaves the pad reset and silent. */
void kbk_pad_silent(void)
{
    kbk->silent = 1;
}
