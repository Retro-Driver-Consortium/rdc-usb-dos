/* rdcunvbrn.h - the NVMe part's own names for its entries (design record 0055,
   section 6), so that the names the base calls are the base's (rdcunvbb.c).
   Given to rdcunvd.c, rdcunvb.c and rdcunvbp.c by the build (wcc386 -fi); the
   host tests of the part do not use it.

   Written new in rdc-usb-dos; not from WINUSB. */
#ifndef RDCUNVBRN_H
#define RDCUNVBRN_H

#define rdcu_nv_init           rdcux_nv_init
#define rdcu_nv_run            rdcux_nv_run
#define rdcu_nv_serve          rdcux_nv_serve
#define rdcu_nv_starting       rdcux_nv_starting
#define rdcu_nv_down           rdcux_nv_down
#define rdcu_nv_rollback       rdcux_nv_rollback
#define rdcu_nv_down_done      rdcux_nv_down_done
#define rdcu_nv_out            rdcux_nv_out
#define rdcu_nv_close          rdcux_nv_close
#define rdcu_nv_up             rdcux_nv_up
#define rdcu_nv_taken_back     rdcux_nv_taken_back
#define rdcu_nv_fence_now      rdcux_nv_fence_now
#define rdcu_nv_shutdown       rdcux_nv_shutdown
#define rdcu_nv_figures        rdcux_nv_figures
#define rdcu_nv_offered        rdcux_nv_offered
#define rdcu_nvb_unsafe_gone   rdcux_nvb_unsafe_gone

#endif /* RDCUNVBRN_H */
