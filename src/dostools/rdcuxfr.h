/* rdcuxfr.h - the DOS transfer tool's command and host services (record 0045).
   Written new in rdc-usb-dos. */
#ifndef RDCUXFR_H
#define RDCUXFR_H

#include "rdcucall.h"

#define XF_OK       0
#define XF_USAGE    1
#define XF_FAILED   2
#define XF_DEPTH    8
#define XF_COUNT    65535UL

enum xf_op { XF_HELP, XF_LIST, XF_CTRL, XF_IN, XF_OUT, XF_CLEAR, XF_QUEUE, XF_BENCH };

struct xf_args {
    enum xf_op op;
    unsigned id, ep, type, request, value, index, depth;
    unsigned long length, count, timeout;
    const char *file;
};

enum xf_file_status { XF_FILE_OK, XF_FILE_OPEN, XF_FILE_IO, XF_FILE_SIZE };

struct xf_io {
    void *ctx;
    unsigned char *data;  /* RDCU_USB_DATA_MAX bytes, offset zero in DOS */
    unsigned version;    /* installation check's public version, zero if absent */
    /* Pack the pointer into req->buf on DOS. Return AX and leave any detail in req. */
    unsigned (*call)(void *ctx, struct rdcu_apireq *req, void *buffer);
    void (*wait)(void *ctx);
    int (*cancelled)(void *ctx);
    enum xf_file_status (*read)(void *ctx, const char *path, unsigned char *data,
                                unsigned long limit, unsigned long *length);
    enum xf_file_status (*write)(void *ctx, const char *path, const unsigned char *data,
                                 unsigned long length, int append);
    void (*line)(void *ctx, const char *line, const char *path);
};

int xf_args(int argc, char **argv, struct xf_args *a, const struct xf_io *io);
int xf_run(const struct xf_args *a, const struct xf_io *io);

#endif
