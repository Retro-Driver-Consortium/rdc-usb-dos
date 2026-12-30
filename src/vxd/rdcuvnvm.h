/* rdcuvnvm.h - a dock's NVMe drives inside Windows 3.x enhanced mode (record
   0010, section 25). An optional part: the rest of the VxD reaches it through
   the table below alone, so that an image without it has a null table.

   Written new in rdc-usb-dos.

   Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng. */
#ifndef RDCUVNVM_H
#define RDCUVNVM_H

#include "rdcuho.h"

struct blkdev;

#define RDCU_VNVM_DISKS 8       /* two controllers, four namespaces each */

struct rdcu_vnvm_part {
    /* Device_Init, with the heap in place: the offer's rows judged, mapped and
       taken. Nothing is written but Memory Space of a row's controller. */
    void (*prepare)(const volatile RDHO_BLOCK *block);
    /* work stack, each pass: the starts, a departure, disks out of the block layer */
    void (*service)(void);
    int (*busy)(void);          /* a start is still owed */
    struct blkdev *(*disk)(unsigned i);     /* disk i of RDCU_VNVM_DISKS, 0 none */
    int (*stop)(void);          /* work stack: flush, shut down, fence; 0: not safe */
    void (*fence)(void);        /* any context: cut off from memory, no wait */
    void (*given_up)(void);     /* under the guard: the request in flight given up, its command dead */
};

const struct rdcu_vnvm_part *rdcu_vnvm_get(void);
extern RDHO_NVME *rdcu_nvme_rows;   /* DOS's own rows of the offer, to mark a drive in (rdcuvxd.c) */
/* Set by rdcuvxfr.c at Device_Init; 0 before it and where the part is not linked. */
extern const struct rdcu_vnvm_part *rdcu_vnvm;

#endif
