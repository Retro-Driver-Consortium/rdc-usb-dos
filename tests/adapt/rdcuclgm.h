/*
 * rdcuclgm.h - the model controllers of the glues' host test
 * (tests/host/rdcuclgd.c; design record 0008, section 19): rdc-usb-core's
 * real contract build on its fake host, each controller a model core of
 * rdcuclgm.c's with a device on its root port 1, so that the test itself
 * includes no header of the interim seam. A host test's code.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#ifndef RDCUCLGM_H
#define RDCUCLGM_H

#include "fakehost.h"

#define GM_CTLS         5

/* The configurations a model device may give */
#define GM_CFG_FULL     0       /* rdcuclgm.c: interface 7 at alternate 0 a vendor's, at 1 a HID;
                                   0 to 4 HID; 5 and 6 mass storage; 9 class FEh */
#define GM_CFG_VENDOR   1       /* one interface, a vendor's */

extern struct RdcuHost GmHost[GM_CTLS];

/* A fresh fake and n controllers, each started with a device of the
   configuration cfg[i] on its root port 1, enumerated; the device hook
   given to every host. Work context after. The count started. */
int GmStart(int n, const int *cfg, FH_DEV_HOOK hook);

/* Controller i's device, the core's handle; NULL once it has left. */
RDCU_DEV *GmDev(int i);

/* The index of the controller whose device dev is; -1 for none. */
int GmIndex(const RDCU_DEV *dev);

/* The device unplugged, or plugged again, at controller i's next work. */
void GmPlug(int i, int plugged);

/* Controller i's work entry, or its deferred entry, in that context;
   after a work, its device found again if it was. */
void GmWork(int i);
void GmTick(int i);

/* The port resets the model made, and whether the next one fails. */
int GmPortResets(void);
void GmResetFail(int fail);

/* Every controller stopped, closed, released and freed. */
void GmFinish(void);

#endif /* RDCUCLGM_H */
