/* rdcuspd.h - the body's pointer speed (rdcuspd.c).

   Written new in rdc-usb-dos (design record 0003, section 6.2); not from
   WINUSB, whose core.h declares mouse_speed among its own seam (not carried,
   D28). */
#ifndef RDCUSPD_H
#define RDCUSPD_H

#include "rdcucpu.h"

/* Half the percentage of the switch /SPEED:n, 25 to 400 percent as WINUSB
   bounds it; 0 is 100 percent. Set by the host before the first motion. */
extern u8 rdcu_mspeed;

/* rdcuspd.c: the relative motion of a pointing device scaled by it, the
   remainders kept so that slow motion is not lost. */
void mouse_speed(int *dx, int *dy);

#endif
