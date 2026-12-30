/* rdculapy.h - RDCULAP.BIN: the keys of an I2C keyboard (rdculapy.c, design record 0061). */
#ifndef RDCULAPY_H
#define RDCULAPY_H

#include "usb.h"

struct win_event_entry;
struct rdch_peer_block;

/* ky_on in rdculap.asm and what follows it there */
struct ky_state {
    u8 on;                      /* KY_* */
    u8 resumes;                 /* ends of a suspend the loader has seen */
};
#define CBF_I2CKBD 0x08000000UL  /* the control block's: /I2CKBD in force and the keyboard not let go */
#define KY_OFF  0
#define KY_ON   1
#define KY_NOPORT 2             /* asked for, but there is no keyboard controller */
#define KY_NOKBC 3              /* asked for, with /NOKBC */

/* ky_block in rdculapy.inc, byte for byte */
#define KY_LOG 16
#pragma pack(push, 1)
struct ky_block {
    u8 head;
    u8 typematics;
    u8 rate, delay;             /* INT 16h AX=0305h, BL and BH */
    u8 note;
    u8 mods;                    /* bits 0 to 3 of 0040:0017 for keys of ours that are down */
    u8 more;
    u8 log[KY_LOG];
};
#pragma pack(pop)

/* What RDCULAPI.MOD reads in the peer block's settings, after the platform's own words and
   before the touch screens' (LAP_FIT_NAMES, rdculaps.h). */
#define KY_SET_KEYS    6        /* bit 0: an I2C keyboard is taken; then INT 16h AX=0305h's delay, */
#define KY_SET_DELAY   1        /* 2 bits from bit 1, */
#define KY_SET_RATE    3        /* and rate, 5 bits from bit 3 */
#define KY_SET_RESUMES 7

/* the ring's key entry (record 0061, section 4) */
#define KY_PAUSE 0xE11D

void keys_init(volatile struct ky_state *state, volatile struct ky_block *block, int asked, int nokbc,
               volatile struct rdch_peer_block *peer);
void keys_entry(unsigned key, unsigned flags);
void keys_up(void);
void keys_leave(void);          /* Windows' enhanced mode starts */
void keys_poll(void);
int keys_wanted(void);

/* the queue in rdculapd.c */
#define KY_OURS 0xDA            /* an entry's command for the bytes of this keyboard (rdculapy.inc) */
unsigned kq_waiting(void);
void kq_key(u8 byte);
int kq_all_in(void);            /* moves what fits to the loader's queue; 0: some stayed */

#endif
