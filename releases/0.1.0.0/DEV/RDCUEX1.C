/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng. */
/* This Source Code Form is subject to the terms of the Mozilla Public
   License, v. 2.0. If a copy of the MPL was not distributed with this file,
   You can obtain one at https://mozilla.org/MPL/2.0/. */

/* rdcuex1.c - finds the driver, shows its version and lists the USB devices.
   GUIDE.TXT, steps 1 to 3. 16-bit Open Watcom. */
#include <stdlib.h>
#include "rdcuexc.h"

static struct rdcu_info info;

int main(void)
{
    struct rdcu_apireq q;
    struct rdcu_usbnode *nodes;
    unsigned long size;
    unsigned status, i, count;

    if (!ex_find()) {
        puts("No RDC USB driver.");
        return 1;
    }
    status = ex_call(&q, RDCU_FN_INFO, 0, 0, 0, &info, sizeof(info));
    if (status != RDCU_E_OK) {
        printf("INFO failed, status %u\n", status);
        return 1;
    }
    printf("Interface %u.%u, %u USB devices\n", info.version >> 8,
           info.version & 0xFF, info.devices);

    /* A call without a buffer asks for the size of the whole list. */
    status = ex_call(&q, RDCU_FN_USBTREE, 0, 0, 0, NULL, 0);
    size = q.retlen;
    if (status == RDCU_E_SMALL && !size)
        return 0;                   /* an empty list */
    if (status != RDCU_E_SMALL || size > 0x8000UL) {
        printf("USBTREE failed, status %u\n", status);
        return 1;
    }
    nodes = malloc((size_t)size);
    if (!nodes) {
        puts("Out of memory.");
        return 1;
    }
    /* A device plugged in between the two calls makes this one fail with
       RDCU_E_SMALL; a program that stays running asks again. */
    status = ex_call(&q, RDCU_FN_USBTREE, 0, 0, 0, nodes, size);
    if (status != RDCU_E_OK) {
        printf("USBTREE failed, status %u\n", status);
        return 1;
    }
    count = (unsigned)(q.retlen / sizeof(*nodes));
    for (i = 0; i < count; i++) {
        const struct rdcu_usbnode *n = &nodes[i];
        if (n->type != RDCU_UN_DEV)
            continue;
        printf("id %u  %04x:%04x  %.40s\n", n->id, n->vid, n->pid, n->product);
    }
    free(nodes);
    return 0;
}
