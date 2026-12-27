/* rdcusrbp.c - the serial part's table of entries (design record 0055,
   section 6): in the part's own data, named to the base by the word of the
   part's boundary object (rdcupart.asm). Compiled with rdcusrbrn.h, so that
   each name here is the part's own function.

   Written new in rdc-usb-dos; not from WINUSB. */
#include "rdcusrbp.h"

const struct rdcu_srp rdcu_srp_part = {
    rdcu_ser_area,
    rdcu_ser_request,
    rdcu_ser_disable,
    rdcu_ser_register,
    rdcu_ser_take,
    rdcu_ser_lost_host,
#if RDCU_API_V09
    rdcu_ser_list,
    rdcu_ser_rate,
    rdcu_ser_poll,
    rdcu_ser_serving,
    rdcu_ser_stopping,
    rdcu_ser_present,
    rdcu_ser_restarted,
    rdcu_ser_discovery,
#endif
};
