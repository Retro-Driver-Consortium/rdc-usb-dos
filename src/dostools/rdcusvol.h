/* rdcusvol.h - the sound mixer's settings file RDCUSND.VOL (design record 0035,
   section 5; question 834): its name and its text form, a device's six volume
   controls, its recording source and its mute, and the reading and the writing
   of the form, kept apart from the programming interface so that the host test
   (tests/wintools/mixtest.c) runs the same code as the programs and the DOS
   driver's start can read what a program wrote.

   The form is INI text (question 834), one section a device:
     [RdcUsbMixer.XXXXXXXX]      the device's key, eight hexadecimal digits
     RdcUsbMixerName=...         the device's name, for a reader; not read
     RdcUsbMixerMaster=L R       the six volumes, two decimal numbers 0 to 65535
     RdcUsbMixerWave=L R
     RdcUsbMixerSynth=L R
     RdcUsbMixerInput=L R
     RdcUsbMixerCd=L R
     RdcUsbMixerLine=L R
     RdcUsbMixerMute=0|1
     RdcUsbMixerSource=MIC|LINE|CD|AUX|MIX|NONE
   at most 16 devices, a seventeenth replacing the oldest. The file is written
   by the programs, never by the driver, after a setting: the mixer program and
   the sound test program share this one formatter (record 0035, section 5).
   Written new in rdc-usb-dos; the record's fields are WINUSB 1.4-pre's struct
   winvolrec, its key WINUSB's vol_key (its src/core/aeng.c and core.h). */
#ifndef RDCUSVOL_H
#define RDCUSVOL_H

#include "rdcuapi.h"

#define SVL_FILE    "RDCUSND.VOL"   /* beside RDCUCORE.BIN; 8.3, D6's prefix */
#define SVL_MAX     RDCU_VOLS_MAX
#define SVL_NAMELEN 48
#define SVL_MAXTEXT 8192            /* the most the shell reads at INIT (record 0035, section 5) */

/* a device's name for the file's RdcUsbMixerName key, found by the record's key */
struct svl_name {
    unsigned long key;
    char name[SVL_NAMELEN];
};

/* the device's key: WINUSB's vol_key, the CRC-32 of (vid << 16) | pid and the
   name (WINUSB's crc32). A program computes it to name a record it writes; the
   name is not read back */
unsigned long svl_key(unsigned short vid, unsigned short pid, const char *name);

/* recs' n records as the file's text, CRLF line endings, into out (size bytes
   with the zero); n at most SVL_MAX. Returns the bytes written, or -1 where
   the text does not fit, nothing written */
int svl_format(const struct rdcu_volrec *recs, int n, const struct svl_name *names, int nnames,
               char *out, unsigned size);

/* the file's text, len bytes, as records in recs (at most max, and at most
   SVL_MAX; a seventeenth replacing the oldest). A line that is not of the form
   is passed over, a value out of range taken as the nearer bound, a key not
   known and the name left; the name is not read. Returns the records made */
int svl_parse(const char *text, unsigned len, struct rdcu_volrec *recs, int max);

/* the record of key in recs (n of them), or -1 */
int svl_find(const struct rdcu_volrec *recs, int n, unsigned long key);

/* the file operations the writer below uses; a program gives the C library's,
   and the host test its own, to model a short write or a failed close */
struct svl_io {
    void *(*open)(const char *path);        /* like fopen(path, "wb"); NULL where it would not open */
    int   (*write)(const void *p, unsigned long size, unsigned long n, void *f); /* like fwrite; 0 wrote all, -1 not */
    int   (*close)(void *f);                /* like fclose; 0 when it went */
    int   (*remove)(const char *path);      /* like remove; 0 when it went */
    int   (*rename)(const char *oldp, const char *newp); /* like rename; 0 when it went */
    int   (*exists)(const char *path);      /* 1 there, 0 confirmed not there (DOS's file or
                                               path not found), -1 any other answer */
};

/* write len bytes of text to path as the settings file (record 0035, section 5):
   a sibling temporary file is written whole and closed, the old file is then put
   aside and the temporary moved into its place, the old file put back where the
   move fails. A leftover backup of a save cut short is recovered first: the file
   put back from it where the file is confirmed gone, the stale backup dropped
   where the file is there; where that cannot be done, or what is there cannot be
   told, the save stops before anything else is touched. No step deletes or moves
   away the last valid settings (the file where it is there, else the backup)
   before the new file is in its place: a failure leaves them in the file or in
   the backup. The path's last four bytes are its extension; the two sibling
   names replace it (the same length). Returns 0 when the file is in place or len
   is zero (nothing written), -1 when it could not be. */
int svl_write_file(const struct svl_io *io, const char *path, const char *text, unsigned len);

#endif
