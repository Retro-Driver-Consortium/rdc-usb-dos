/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng. */
/* This Source Code Form is subject to the terms of the Mozilla Public
   License, v. 2.0. If a copy of the MPL was not distributed with this file,
   You can obtain one at https://mozilla.org/MPL/2.0/. */

/* rdcuex2.c - a USB control transfer to a device no driver of ours serves: reads
   the device descriptor. GUIDE.TXT, step 4. 16-bit Open Watcom.
   Usage: RDCUEX2 id     (the id that RDCUEX1 shows) */
#include <stdlib.h>
#include "rdcuexc.h"

/* GET_DESCRIPTOR(device): bmRequestType 80h, bRequest 6, wValue 0100h */
#define GET_DEVICE_DESCRIPTOR 0x01000680UL

static unsigned char data[18];

int main(int argc, char **argv)
{
    struct rdcu_apireq q;
    struct rdcu_usbident ident;
    unsigned long handle, ticket;
    unsigned status, i, id, tries;

    if (argc != 2 || !(id = (unsigned)atoi(argv[1]))) {
        puts("Usage: RDCUEX2 id");
        return 1;
    }
    if (!ex_find()) {
        puts("No RDC USB driver.");
        return 1;
    }
    /* IDENT: the device's generation number, which OPEN takes. */
    status = ex_call(&q, RDCU_FN_USB_IDENT, id, 0, 0, &ident, sizeof(ident));
    if (status != RDCU_E_OK) {
        printf("IDENT failed, status %u\n", status);
        return 1;
    }
    if (!(ident.flags & RDCU_USB_IDENT_ELIGIBLE)) {
        puts("This device cannot be opened.");
        return 1;
    }
    status = ex_call(&q, RDCU_FN_USB_OPEN, id, ident.generation, 0, NULL, 0);
    if (status != RDCU_E_OK) {
        printf("OPEN failed, status %u\n", status);
        return 1;
    }
    handle = q.retlen;

    /* CONTROL starts the transfer and gives a ticket; POLL collects it. A read
       has no buffer at the start: POLL takes it. */
    status = ex_call(&q, RDCU_FN_USB_CONTROL, handle, GET_DEVICE_DESCRIPTOR, 0,
                     NULL, sizeof(data));
    if (status == RDCU_E_OK) {
        ticket = q.retlen;
        for (tries = 0;; tries++) {
            status = ex_call(&q, RDCU_FN_USB_POLL, handle, ticket, 0, data,
                             sizeof(data));
            if (status != RDCU_E_PENDING || tries >= 200)
                break;
            ex_tick();
        }
    }
    if (status == RDCU_E_OK) {
        for (i = 0; i < q.retlen; i++)
            printf("%02x ", data[i]);
        puts("");
    } else {
        printf("Transfer failed, status %u\n", status);
    }
    ex_call(&q, RDCU_FN_USB_CLOSE, handle, 0, 0, NULL, 0);
    return status == RDCU_E_OK ? 0 : 1;
}
