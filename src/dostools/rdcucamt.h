/* rdcucamt.h - the DOS tool's camera view and capture (record 0036, step C4b).
   Written new in rdc-usb-dos. */
#ifndef RDCUCAMT_H
#define RDCUCAMT_H

#include "rdcuapi.h"
#include "rdcucamf.h"

/* Driver statuses pass through unchanged. */
#define CT_CANCEL   (-1)
#define CT_NOMEM    (-2)
#define CT_TIMEOUT  (-3)
#define CT_MODE     (-4)
#define CT_FRAME    (-5)
#define CT_FILE     (-6)
#define CT_REMOVE   (-7)
#define CT_ABSENT   (-8)
#define CT_RESTORE  (-9)
#define CT_UNCERTAIN (-10)      /* DOS signalled a critical error during create or rename */

/* INT 24h flags in AH and replies in AL (DOS 3.1 and later). */
#define CT_CRIT_FAIL_OK   0x08
#define CT_CRIT_RETRY_OK  0x10
#define CT_CRIT_IGNORE_OK 0x20
#define CT_CRIT_RETRIES   3
#define CT_CRIT_IGNORE    0
#define CT_CRIT_RETRY     1
#define CT_CRIT_FAIL      3

struct ct_critical_state {
    unsigned retries;
    unsigned failed;              /* sticky for the command */
    unsigned occurred;            /* reset before an operation whose outcome is checked */
};

unsigned ct_critical(unsigned flags, volatile struct ct_critical_state *state);

struct ct_io {
    void *ctx;
    unsigned char *buf;          /* shared call buffer */
    unsigned capacity;
    int (*call)(void *, unsigned fn, unsigned id, unsigned long arg,
                unsigned char *buf, unsigned capacity, unsigned long *used);
    void (*wait)(void *);
    int (*interrupted)(void *);   /* zero, CT_CANCEL or CT_FILE */
    /* On CT_UNCERTAIN, open and reserve return a candidate path without ownership. */
    int (*open)(void *, const char *);
    int (*write)(void *, const unsigned char *, unsigned);
    int (*seek)(void *, unsigned long);
    int (*close)(void *);
    /* File names are writable FILENAME_MAX-byte buffers. */
    char *temp;
    char *backup;
    int (*destination)(void *, const char *);  /* absent: 0, replaceable: 1, error: -1 */
    int (*reserve)(void *, const char *, char *); /* sets path if created or uncertain */
    int (*rename)(void *, const char *, const char *); /* zero, CT_FILE or CT_UNCERTAIN */
    int (*remove)(void *, const char *, unsigned *critical);
    FILE *out;
};

/* With no file, list the cameras. Otherwise save one frame of the first present camera. */
int ct_run(const struct ct_io *io, unsigned mode, const char *file, int *stop_status);
const char *ct_message(int status);

#endif
