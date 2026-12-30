/* rdcunvbp.h - the entries of the NVMe part (design record 0055, section 6;
   record 0052): the base of RDCUCORE.BIN reaches the part through this table
   alone, filled with stubs that answer "no NVMe drive" until a loaded part's
   own table is copied over them.

   Written new in rdc-usb-dos; not from WINUSB. */
#ifndef RDCUNVBP_H
#define RDCUNVBP_H

#include "rdcucpu.h"
#include "rdcutest.h"
#include "rdcuplt.h"

struct rdcu_nvp {
    void (*nv_init)(int off);
    void (*nv_run)(void);
    void (*nv_serve)(void);
    int (*nv_starting)(void);
    void (*nv_down)(int how);
    void (*nv_rollback)(void);
    int (*nv_down_done)(void);
    int (*nv_out)(void);
    void (*nv_close)(void);
    void (*nv_up)(void);
    void (*nv_taken_back)(void);
    void (*nv_fence_now)(void);
    int (*nv_shutdown)(void);
    void (*nv_figures)(void);
    int (*nv_offered)(unsigned i, struct rdcu_nv_offered *out);
    unsigned long (*nvb_unsafe_gone)(void);
};

/* Before the first use of the part: own is rdcu_params' own word. */
void rdcu_nvp_load(unsigned long own);

#endif /* RDCUNVBP_H */
