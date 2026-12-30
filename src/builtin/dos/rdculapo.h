/* rdculapo.h - included by the compiler before rdc-winhid's kbc.c: its writes to the
   keyboard controller go through kbk_outb, so that the loader knows of them (design record
   0058, section 6). Written new in rdc-usb-dos. */
#include "usb.h"

void kbk_outb(u16 port, u8 v);
#define outb(port, v) kbk_outb(port, v)
