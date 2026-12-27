/* rdcuini.h - the mixer settings file, RDCUSND.VOL, as INI text (design record
   0035, section 5; roadmap question 834): the parser that makes the records
   from the file the shell read at INIT, and the records themselves, kept by
   the DOS host for RDCU_FN_AUD_VOLS.

   The file's form is written new here. Its records are WINUSB 1.4-pre's
   `struct winvolrec` (32 bytes; its src/tools/audtest.c), whose layout
   rdcuapi.h gives as `struct rdcu_volrec`; the section and the keys are this
   repository's drafts under question 834's decision (a): a section
   `[RdcUsbMixer.XXXXXXXX]` for each device, the eight hexadecimal digits its
   key, and the keys of the parser's table (rdcuini.c), each documented in
   docs/using/dos-sound.md.

   No C runtime and no operating system: the image calls this, and the sound
   test program and the mixer program may call rdcu_ini_parse with their own
   array and their own log, the records' layout being the interface's. */
#ifndef RDCUINI_H
#define RDCUINI_H

#include "rdcuapi.h"

/* the file's name, in the folder RDCUCORE.BIN was loaded from (record 0035,
   section 5); 8.3, D6's prefix */
#define RDCU_INI_NAME       "RDCUSND.VOL"
/* a section's first characters; the eight hexadecimal digits after the dot are
   the device's key, WINUSB's CRC-32 of its ids and name */
#define RDCU_INI_SECTION    "RdcUsbMixer."

/* the longest key or value the parser reads: a longer one is a line too long,
   logged and passed over, and the lines after it are read as usual */
#define RDCU_INI_KEYMAX     64
#define RDCU_INI_VALMAX     160

/* the records the file may hold, WINUSB's MAXVREC; a seventeenth replaces the
   oldest (record 0035, section 5) */
#define RDCU_INI_MAXREC     RDCU_VOLS_MAX

/* the file's text as the shell read it, into the caller's array of at most max
   records: the records made, oldest first. A key the parser does not know is
   logged through log (where log is not NULL) and passed over; a value out of
   range is taken as the nearer bound; a line that does not read is logged and
   passed over. Each record is zeroed before it is filled. */
int rdcu_ini_parse(const char *text, unsigned long len, struct rdcu_volrec *recs, int max,
                   void (*log)(const char *line));

/* the host's own state, for the DOS image: the records the file made, and the
   path the shell read it from (zero-terminated, at most RDCU_VOLS_PATHMAX
   bytes with its zero). */
void rdcu_ini_logger(void (*log)(const char *line));
int rdcu_ini_read(const char *text, unsigned long len, const char *path);
void rdcu_ini_reset(void);
int rdcu_ini_count(void);
int rdcu_ini_get(struct rdcu_volrec *out, int max);          /* the records copied */
int rdcu_ini_set(const struct rdcu_volrec *in, int n);       /* the records kept */
unsigned long rdcu_ini_crc(unsigned long crc, const unsigned char *p, unsigned n);
void rdcu_ini_store(const struct rdcu_volrec *rec);
int rdcu_ini_find(unsigned long key, struct rdcu_volrec *out);  /* 1 found */
unsigned long rdcu_ini_path(char *out, unsigned long max);   /* bytes written, the zero included */

/* the i-th key's name, in the parser's table's order, 0 past the last: the
   formatter the sound test program and the mixer program share writes the keys
   through this, so that their names live in the table alone
   (scripts/check-settings.py refuses a name written anywhere else) */
const char *rdcu_ini_keyname(unsigned i);

#endif
