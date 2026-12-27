/* rdcucambp.h - the entries of the camera part (design record 0055,
   section 6): the base of RDCUCORE.BIN reaches the part through this table
   alone, filled with stubs that answer "not there" until a loaded part's own
   table is copied over them.

   Written new in rdc-usb-dos; not from WINUSB. */
#ifndef RDCUCAMBP_H
#define RDCUCAMBP_H

#include "rdcuhost.h"
#include "rdcucpu.h"
#include "rdcutest.h"
/* the core's codes of these two names; the interface's stand here */
#undef RDCU_E_IO
#undef RDCU_E_BUSY
#include "rdcuapi.h"
#include "rdcuclcb.h"
#include "rdcucamh.h"

struct rdcu_camp {
    unsigned short (*rdcu_cam_call)(struct rdcu_cam_glue *g, struct rdcu_apireq *r, UCHAR *buf);
    void (*rdcu_camh_gone)(void);
    struct rdcu_cam_glue * (*rdcu_camh_register)(const struct rdcu_camh_ops *ops, const struct rdcu_cam_plan_scratch *scratch, ULONG pool_kb, ULONG pool_max_kb);
    void (*rdcu_camh_service)(int stopping);
};

/* Before the first use of the part: own is rdcu_params' own word. */
void rdcu_camp_load(unsigned own);

#endif /* RDCUCAMBP_H */
