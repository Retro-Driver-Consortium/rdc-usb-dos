/* rdcucambp.c - the camera part's table of entries (design record 0055,
   section 6): in the part's own data, named to the base by the word of the
   part's boundary object (rdcupart.asm). Compiled with rdcucambrn.h, so that
   each name here is the part's own function.

   Written new in rdc-usb-dos; not from WINUSB. */
#include "rdcucambp.h"

const struct rdcu_camp rdcu_camp_part = {
    rdcu_cam_call,
    rdcu_camh_gone,
    rdcu_camh_register,
    rdcu_camh_service,
};
