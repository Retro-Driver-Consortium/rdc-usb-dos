#ifndef RDCUSERP_H
#define RDCUSERP_H

#include <stdio.h>
#include "rdcucall.h"

#define SER_ROWS 2

struct ser_io {
    /* Return whether a valid public block was found and give its version. */
    int (*find)(void *ctx, unsigned *version);
    rc_intr call;
    rc_wait wait;
    void *ctx;
    unsigned long reply_address;
};

int ser_run(int argc, char **argv, const struct ser_io *io,
            struct rdcu_serport *rows, FILE *out, FILE *err);

#endif
