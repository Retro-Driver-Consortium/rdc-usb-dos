/* rdcusndbp.c - the sound and MIDI part's table of entries (design record 0055,
   section 6): in the part's own data, named to the base by the word of the
   part's boundary object (rdcupart.asm). Compiled with rdcusndbrn.h, so that
   each name here is the part's own function.

   Written new in rdc-usb-dos; not from WINUSB. */
#include "rdcusndbp.h"

const struct rdcu_sndp rdcu_sndp_part = {
    RdcuAuBrAttach,
    RdcuAuBrDetach,
    RdcuAuBrWork,
    RdcuAuClMixer,
    RdcuAuMbAttach,
    RdcuAuMbDetach,
    RdcuAuMbWork,
    RdcuUac1Parse,
    RdcuUac3Function,
    RdcuUacFunction,
    RdcuUacVersion,
    adev_get,
    aeng_busy,
    aeng_ctl,
    aeng_dev_midi,
    aeng_init,
    aeng_mix,
    aeng_open,
    aeng_poll,
    aeng_set,
    aeng_shutdown,
    &RdcuAuClass,
    &RdcuMdClass
};
