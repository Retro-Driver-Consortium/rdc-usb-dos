/* rdcutbp.c - the Thunderbolt and USB4 part's table of entries (design
   record 0055, section 6.3): in the part's own data, named to the base by
   the word of the part's boundary object (rdcupart.asm). Compiled with
   rdcutbrn.h, so that each name here is the part's own function.

   Written new in rdc-usb-dos; not from WINUSB. */
#include "rdcutbp.h"

const struct rdcu_tbp rdcu_tbp_part = {
    rdcu_tb_boot,
    rdcu_tb_scan,
    rdcu_tb_starting,
    rdcu_tb_run,
    rdcu_tb_up,
    rdcu_tb_down,
    rdcu_tb_down_done,
    rdcu_tb_shutdown,
    rdcu_tb_view,
    rdcu_tbo_apply,
    rdcu_hp_wanted,
    rdcu_hp_settling,
    rdcu_tsv_is,
    rdcu_tsv_svc_dma_alloc,
    rdcu_tsv_svc_dma_free,
    rdcu_tsv_svc_dma_keep,
    rdcu_tsv_svc_pci_read,
    rdcu_tsv_svc_pci_write,
    rdcu_tsv_svc_pci_read_at,
    rdcu_tsv_svc_pci_write_at,
    rdcu_tsv_svc_sleep,
    rdcu_tsv_svc_wait_cancelled,
    rdcu_tsv_svc_wait_cancel,
    rdcu_tsv_svc_wake_work,
    rdcu_tb_host_loc,
    rdcu_tb_up_done,
    rdcu_hp_nv
};
