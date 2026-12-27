/* rdcusini.h - the mixer settings while Windows runs in 386 enhanced mode:
   SYSTEM.INI's section [rdcusnd.drv] (design record 0035, sections 5 and 15),
   written by RDCUMIX.EXE and set again by RDCUSND.DRV. A key names one control
   of one device by its ids. No C library, no system header. */
#ifndef RDCUSINI_H
#define RDCUSINI_H

#define SINI_SECTION    "rdcusnd.drv"
#define SINI_FILE       "system.ini"
#define SINI_PREFIX     "RdcUsbMixer."
#define SINI_KEY_BYTES  40
#define SINI_VALUE_BYTES 16
#define SINI_CTLS       8

/* the i'th control kept, in the order it is set: volumes, mute, source */
unsigned long sini_ctl(int i);
void sini_key(char *out, unsigned short vid, unsigned short pid, int i);
/* 1: text is a value of the i'th control, in *value; 0: nothing is to be set */
int sini_parse(const char *text, int i, unsigned long *value);
void sini_format(char *out, int i, unsigned long value);

#endif
