/* Where a device is connected, for a disk found again inside Windows (design
   record 0010, sections 9 and 19.8). The DOS driver and the VxD both take it
   from here, so that equal words mean the same socket. */
#ifndef RDCUPLAC_H
#define RDCUPLAC_H

#include "rdcuhost.h"

/* *port: the controller's bus, device and function above its root port's
   number. *route: the ports of the hubs below that, four bits each, the
   device's own lowest. 0, and both words 0: not known, which is no place. */
static int rdcu_place(RDCU_DEV *dev, RDCU_U32 bdf, RDCU_U32 *port, RDCU_U32 *route)
{
    RDCU_DEV_INFO di;
    RDCU_U32 path = 0, shift;

    *port = *route = 0;
    for (shift = 0; dev != RDCU_NULL && RdcuDevInfo(dev, &di) == RDCU_OK && di.Port != 0; shift += 4) {
        if (di.Parent == RDCU_NULL) {
            if (di.Port > 0xFF) return 0;
            *port = bdf << 8 | di.Port;
            *route = path;
            return 1;
        }
        if (di.Port > 15 || shift > 28) return 0;
        path |= di.Port << shift;
        dev = di.Parent;
    }
    return 0;
}

#endif
