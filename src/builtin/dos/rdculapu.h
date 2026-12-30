/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The serial touch screen (design record 0062, section 8): the image's side of rdculapu.inc.
   Written new in rdc-usb-dos. */
#ifndef RDCULAPU_H
#define RDCULAPU_H

#define SER_RING 512

/* The block at srb in rdculapu.inc, byte for byte. */
#pragma pack(push, 1)
struct rdculap_ser {
    unsigned short base;
    unsigned char irq, state;           /* SER_* */
    unsigned long vector;               /* the handler, offset and segment */
    unsigned long old;                  /* the vector it replaced */
    unsigned short head, tail;
    unsigned char ier, err, fired;
    unsigned char result;               /* SER_R_*, for INIT's line */
    unsigned char fitted, com;
    unsigned short count, since;
    unsigned char ring[SER_RING];
};
#pragma pack(pop)

enum { SER_OFF, SER_ON, SER_DROPPED };

/* result: 0 no switch, 1 taken, else why not: twport_claim's answer plus SER_R_CLAIM */
#define SER_R_NONE      0
#define SER_R_TAKEN     1
#define SER_R_WRONG     2               /* the switch cannot be read */
#define SER_R_CLAIM     2

/* From rdculapd.c. options: the DEVICE= line's tail; settings: the peer block's payload, may be
   NULL; debug_port: the log's, or 0. */
void lap_serial_init(volatile struct rdculap_ser *, const char *options,
                     volatile unsigned char *settings, volatile unsigned short *settings_seq,
                     unsigned debug_port);
void lap_serial_poll(void);             /* after the event ring's poll */
void lap_serial_release(void);          /* enhanced mode takes the hardware */
void lap_serial_again(void);            /* it has given it back */

#endif
