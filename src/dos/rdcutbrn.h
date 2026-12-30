/* rdcutbrn.h - the Thunderbolt and USB4 part's own names for its entries
   (design record 0055, section 6.3), so that the names the base calls are
   the base's (rdcutbb.c). Given to the part's units by the build (wcc386
   -fi); the host tests of those units do not use it.

   Written new in rdc-usb-dos; not from WINUSB. */
#ifndef RDCUTBRN_H
#define RDCUTBRN_H

#define rdcu_tb_boot                 rdcux_tb_boot
#define rdcu_tb_scan                 rdcux_tb_scan
#define rdcu_tb_starting             rdcux_tb_starting
#define rdcu_tb_run                  rdcux_tb_run
#define rdcu_tb_up                   rdcux_tb_up
#define rdcu_tb_down                 rdcux_tb_down
#define rdcu_tb_down_done            rdcux_tb_down_done
#define rdcu_tb_shutdown             rdcux_tb_shutdown
#define rdcu_tb_view                 rdcux_tb_view
#define rdcu_tbo_apply               rdcux_tbo_apply
#define rdcu_hp_wanted               rdcux_hp_wanted
#define rdcu_hp_settling             rdcux_hp_settling
#define rdcu_tsv_is                  rdcux_tsv_is
#define rdcu_tsv_svc_dma_alloc       rdcux_tsv_svc_dma_alloc
#define rdcu_tsv_svc_dma_free        rdcux_tsv_svc_dma_free
#define rdcu_tsv_svc_dma_keep        rdcux_tsv_svc_dma_keep
#define rdcu_tsv_svc_pci_read        rdcux_tsv_svc_pci_read
#define rdcu_tsv_svc_pci_write       rdcux_tsv_svc_pci_write
#define rdcu_tsv_svc_pci_read_at     rdcux_tsv_svc_pci_read_at
#define rdcu_tsv_svc_pci_write_at    rdcux_tsv_svc_pci_write_at
#define rdcu_tsv_svc_sleep           rdcux_tsv_svc_sleep
#define rdcu_tsv_svc_wait_cancelled  rdcux_tsv_svc_wait_cancelled
#define rdcu_tsv_svc_wait_cancel     rdcux_tsv_svc_wait_cancel
#define rdcu_tsv_svc_wake_work       rdcux_tsv_svc_wake_work
#define rdcu_tb_host_loc             rdcux_tb_host_loc
#define rdcu_tb_up_done              rdcux_tb_up_done
#define rdcu_hp_nv                   rdcux_hp_nv

#endif /* RDCUTBRN_H */
