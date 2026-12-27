/* rdcuspd.c - the body's pointer speed: the relative motion of a mouse scaled
   by the percentage of the switch /SPEED:n.

   Adapted from WINUSB 1.2's src/core/winlib.c (its mouse_speed, lines 247 to
   265), at https://github.com/ages2001/WINUSB, commit
   931b07fed072d1234be0c9c70c0760d43a746722, which carries no notice of its
   own; held to it by scripts/arrival/dos-ranges.json (design record 0003,
   section 6.2). The rest of winlib.c is not carried: its formatter, log, pool
   and delays are rdc-usb-core's here (D28). */
#include "rdcuspd.h"

/* half the percentage, as WINUSB keeps it in a byte (its struct windos, mspeed):
   0 is 100 percent; set by the host from the switch */
u8 rdcu_mspeed;

/* /SPEED:n (25..400 percent): the motion scaled, the remainders kept so that slow
   movements are not lost */
void mouse_speed(int *dx, int *dy)
{
    static s32 rx, ry;
    u32 pct = (u32)rdcu_mspeed * 2;
    s32 x, y;
    if (!pct || pct == 100) return;
    x = *dx * (s32)pct + rx;
    y = *dy * (s32)pct + ry;
    *dx = (int)(x / 100);
    *dy = (int)(y / 100);
    rx = x - (s32)*dx * 100;
    ry = y - (s32)*dy * 100;
}
