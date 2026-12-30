/* rdculapk.h - RDCULAP.BIN's side of the keyboard controller's part (design record 0058,
   sections 6 and 9; the calls are in README.md beside this file). Written new in
   rdc-usb-dos. */
#ifndef RDCULAPK_H
#define RDCULAPK_H

#include "usb.h"

/* The block at kbk_shared in rdculapk.inc, byte for byte. */
struct kbk_shared {
    u8 ccb;             /* the command byte, both disable bits clear */
    u8 state;           /* KBK_* */
    u8 spent;           /* the start's budget is spent */
    u8 taken;           /* bytes of the pad read: the watch's progress */
    u8 silent;          /* the pad is reset and silent: kbk_close may leave its port on */
    u8 wrote;           /* ports 60h and 64h were written: kbw_leave sends AEh */
};

#define KBK_STOOD   0x01
#define KBK_TRIP    0x02
#define KBK_PASS    0x04
#define KBK_CLOSED  0x08
#define KBK_SHUT    0x10

void kbk_core_init(u32 shared_lin);
int kbk_may_take(void);
void kbk_taken(void);
int kbk_stood_down(void);
void kbk_pad_silent(void);
void kbk_outb(u16 port, u8 v);

#endif
