/* rdcunvbp.c - the NVMe part's table of entries (design record 0055, section
   6): in the part's own data, named to the base by the word of the part's
   boundary object (rdcupart.asm). Compiled with rdcunvbrn.h, so that each name
   here is the part's own function.

   Written new in rdc-usb-dos; not from WINUSB. */
#include "rdcunvbp.h"

const struct rdcu_nvp rdcu_nvp_part = {
    rdcu_nv_init,
    rdcu_nv_run,
    rdcu_nv_serve,
    rdcu_nv_starting,
    rdcu_nv_down,
    rdcu_nv_rollback,
    rdcu_nv_down_done,
    rdcu_nv_out,
    rdcu_nv_close,
    rdcu_nv_up,
    rdcu_nv_taken_back,
    rdcu_nv_fence_now,
    rdcu_nv_shutdown,
    rdcu_nv_figures,
    rdcu_nv_offered,
    rdcu_nvb_unsafe_gone,
};
