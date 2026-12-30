/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Touch screens and their calibration (design record 0062, section 4): what RDCULAPI.MOD,
   RDCULAP.SYS and RDCULAPC.EXE keep for each other in the settings payload of the peer block
   (rdchpeer.h), whose first six bytes are the options. Offsets from that payload's start. */
#ifndef RDCULAPS_H
#define RDCULAPS_H

#define LAP_SCREENS     4       /* I2C screens, and fits */
#define LAP_NAME_SIZE   12
/* RDCULAP.SYS at INIT, then the program, under settings_seq: whose the fits are */
#define LAP_FIT_NAMES   8
/* the program */
#define LAP_ASK         56      /* the screen it reads: 0, 1 to 4, LAP_ASK_SERIAL, LAP_ASK_ANY */
#define LAP_BEAT        57      /* changed at least once a second while it reads */
/* the module */
#define LAP_SEEN_SEQ    58      /* odd while it writes the names */
#define LAP_SEEN        60      /* the screens that are there */
#define LAP_SAMPLE      108
/* RDCULAP.BIN: the serial screen */
#define LAP_SERIAL      114
#define LAP_SER_STATE   0       /* byte: 1 the port is the driver's */
#define LAP_SER_NAME    2
#define LAP_SER_SAMPLE  14
/* RDCULAP.SYS at INIT: the path of its image as the DEVICE= line gave it, RDCULAP.INI's folder */
#define LAP_PATH        136
#define LAP_PATH_SIZE   80
#define LAP_END         216

#define LAP_ASK_SERIAL  5
#define LAP_ASK_ANY     255
#define LAP_LEASE_TICKS 55      /* three seconds without a beat: the pointer has the screen again */

/* a sample */
#define LAP_S_X         0
#define LAP_S_Y         2
#define LAP_S_FLAGS     4
#define LAP_S_COUNT     5       /* written last */
#define LAP_S_DOWN      0x01    /* and at a place that is known */
#define LAP_S_MORE      0x02    /* more than one finger */
#define LAP_S_SCREEN    4       /* shift: the screen, 1 to 4 */

/* a name: the kind; I2C: the bus address, vendor, product, 0, CRC-32 of the controller's path.
   The two bytes at LAP_NAME_CHECK hold a check of the fit where it is a fit's name; they are no
   part of the name. */
#define LAP_KIND_I2C    1
#define LAP_KIND_SERIAL 2
#define LAP_NAME_CHECK  6

#ifdef LAP_NAMES                        /* after rdchcrc.h */
static int lap_same_name(const unsigned char *a, const unsigned char *b)
{
    unsigned i;
    for (i = 0; i < LAP_NAME_SIZE; ++i)
        if (a[i] != b[i] && i != LAP_NAME_CHECK && i != LAP_NAME_CHECK + 1) return 0;
    return 1;
}

/* The check of a fit: the low half of the CRC-32 of its name and its record of 64 bytes. */
static unsigned lap_fit_check(const unsigned char *name, const unsigned char *record)
{
    rdch_u32 crc = rdch_crc32(0, name, LAP_NAME_CHECK);
    crc = rdch_crc32(crc, name + LAP_NAME_CHECK + 2, LAP_NAME_SIZE - LAP_NAME_CHECK - 2);
    return (unsigned)(rdch_crc32(crc, record, 64) & 0xFFFFU);
}
#endif

#endif
