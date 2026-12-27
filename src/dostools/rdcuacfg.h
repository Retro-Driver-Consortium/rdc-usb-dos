/* rdcuacfg.h - the sound test program's mixer settings file (roadmap task 8.7; question
   860): the file's name, the records of a device's six volume controls, its recording
   source and its mute, and the reading and writing of the file, kept apart from the
   programming interface so that the host test (tests/dostool/audtest.c) runs the same code
   as the program and the driver's start can read what the program wrote.

   The file's form is written new here; the record's fields are WINUSB 1.4-pre's `struct
   winvolrec` (its src/tools/audtest.c, SHA-256
   25ff43a2e43934aec5d423cfa0d53e2c18e87728b9bd060dd27ddcd3932667b7), whose file the
   program's `save_vols` writes. */
#ifndef RDCUACFG_H
#define RDCUACFG_H

#define AUC_NAME    "RDCUAUD.VOL"   /* 8.3, D6's prefix; in the folder given to auc_path */
#define AUC_VOLS    6               /* MASTER, WAVE, SYNTH, INPUT, CD and LINE */
#define AUC_MAX     16              /* the records the program keeps, as WINUSB's array */

/* the file: a 16-byte header and 32-byte records, every field little-endian */
#define AUC_HDR     16
#define AUC_REC     32
#define AUC_VERSION 1
#define AUC_MAGIC   "RDCUAVOL"      /* 8 bytes */

/* a device's settings; each volume control is left | right << 16, 16 bits each */
struct auc_vol {
    unsigned long key;              /* the device's identity, carried as the interface gives it */
    unsigned long vol[AUC_VOLS];
    unsigned char src;              /* the recording source */
    unsigned char mute;             /* 0 or 1 */
};

#define AUC_OK       0
#define AUC_ENOENT  (-1)            /* no file there: no settings kept */
#define AUC_ENOTOURS (-2)           /* not this file: short of its header, or another magic */
#define AUC_EFORM   (-3)            /* a header or a record that does not check */
#define AUC_EFULL   (-4)            /* more records than the caller's array, or than AUC_MAX */
#define AUC_EIO     (-5)            /* a read or a write failed */
#define AUC_EPATH   (-6)            /* the name does not fit the buffer */

/* "<dir>\RDCUAUD.VOL", dir empty or NULL for the name alone; a dir ending in ':' or '\'
   is used as it is, any other has one '\' put after it; out zeroed where it does not fit */
int auc_path(char *out, unsigned size, const char *dir);

/* the records of the file at path into recs, at most max; *n the number read, 0 where the
   answer is not AUC_OK. A file of another magic, another version, another record size or
   another length than its count states, or with a field of its own set, is refused whole
   (question 860) */
int auc_read(const char *path, struct auc_vol *recs, int max, int *n);

/* recs' n records written to path, replacing any file there; n at most AUC_MAX */
int auc_write(const char *path, const struct auc_vol *recs, int n);

/* the record of key, or -1 */
int auc_find(const struct auc_vol *recs, int n, unsigned long key);

#endif
