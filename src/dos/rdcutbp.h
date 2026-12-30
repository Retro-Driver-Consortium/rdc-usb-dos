/* rdcutbp.h - the entries of the Thunderbolt and USB4 part (design record
   0055, sections 6.3 and 6.5): the base of RDCUCORE.BIN reaches the part
   through this table alone, filled with stubs that answer "not there" until
   a loaded part's own table is copied over them.

   Written new in rdc-usb-dos; not from WINUSB. */
#ifndef RDCUTBP_H
#define RDCUTBP_H

#include "rdcutsv.h"
#include "rdcutbo.h"

struct rdcu_nv_side;                    /* rdcuplt.h */

struct rdcu_tbp {
    void (*tb_boot)(void);
    void (*tb_scan)(const unsigned long *locs, unsigned n, unsigned long missed);
    int (*tb_starting)(void);
    void (*tb_run)(void);
    void (*tb_up)(void);
    void (*tb_down)(int how);
    int (*tb_down_done)(void);
    int (*tb_shutdown)(void);
    unsigned (*tb_view)(void *out, unsigned max);
    void (*tbo_apply)(unsigned opts2);
    int (*hp_wanted)(void);
    int (*hp_settling)(void);
    int (*tsv_is)(const RDCU_HOST *h);
    void * (*tsv_svc_dma_alloc)(RDCU_HOST *host, RDCU_SIZE size, RDCU_SIZE align, RDCU_SIZE boundary, RDCU_DEVADDR *devaddr);
    void (*tsv_svc_dma_free)(RDCU_HOST *host, void *p, RDCU_SIZE size);
    void (*tsv_svc_dma_keep)(RDCU_HOST *host);
    RDCU_STATUS (*tsv_svc_pci_read)(RDCU_HOST *host, RDCU_U32 offset, void *buffer, RDCU_U32 length, RDCU_U32 *moved);
    RDCU_STATUS (*tsv_svc_pci_write)(RDCU_HOST *host, RDCU_U32 offset, const void *buffer, RDCU_U32 length, RDCU_U32 *moved);
    RDCU_STATUS (*tsv_svc_pci_read_at)(RDCU_HOST *host, RDCU_U32 bus, RDCU_U32 device, RDCU_U32 function, RDCU_U32 offset, void *buffer, RDCU_U32 length, RDCU_U32 *moved);
    RDCU_STATUS (*tsv_svc_pci_write_at)(RDCU_HOST *host, RDCU_U32 bus, RDCU_U32 device, RDCU_U32 function, RDCU_U32 offset, const void *buffer, RDCU_U32 length, RDCU_U32 *moved);
    RDCU_U32 (*tsv_svc_sleep)(RDCU_HOST *host, RDCU_U32 ms);
    RDCU_U32 (*tsv_svc_wait_cancelled)(RDCU_HOST *host);
    void (*tsv_svc_wait_cancel)(RDCU_HOST *host, RDCU_U32 reason);
    void (*tsv_svc_wake_work)(RDCU_HOST *host);
    /* design record 0052: the NVMe side, which stays in the base */
    unsigned long (*tb_host_loc)(unsigned i);
    int (*tb_up_done)(void);
    void (*hp_nv)(const struct rdcu_nv_side *side);
};

#include "rdcutbl.h"

#endif /* RDCUTBP_H */
