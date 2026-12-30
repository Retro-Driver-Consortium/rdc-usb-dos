/* SPDX-License-Identifier: GPL-2.0-or-later */
/* rdculavl.h - included by the compiler before each C file of RDCULAP.386. The device code
   keeps no log here: bytes that go through the keyboard controller are not written down.
   In kbc.c alone the ports go through rdculavh.c, which counts the pad's bytes and knows of
   each write. Written new in rdc-usb-dos. */
#ifndef RDCULAVL_H
#define RDCULAVL_H

#define HIDTRACE_H
#define HID_LOG(level, args) ((void)0)
#define HID_LOG_DEBUG(level, args) ((void)0)
#define HID_LOG_DEBUG2(level, args) ((void)0)

int smbtp_reached(void);        /* asked by ps2.c, in no header of the pin */

#ifdef LAP_PORTS
#include "usb.h"
u8 lap_inb(u16 port);
void lap_outb(u16 port, u8 v);
#define inb(port) lap_inb(port)
#define outb(port, v) lap_outb(port, v)
#endif

#endif
