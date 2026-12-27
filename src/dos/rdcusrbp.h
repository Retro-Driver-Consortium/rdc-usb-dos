/* rdcusrbp.h - the entries of the serial part (design record 0055, section 6):
   the base of RDCUCORE.BIN reaches the part through this table alone, filled
   with stubs that answer "no serial port" until a loaded part's own table is
   copied over them.

   Written new in rdc-usb-dos; not from WINUSB. */
#ifndef RDCUSRBP_H
#define RDCUSRBP_H

#include "rdcuhost.h"
#include "rdcucpu.h"
#include "rdcusrg.h"
/* Use the DOS API statuses after the core headers. */
#undef RDCU_E_IO
#undef RDCU_E_BUSY
#include "rdcuapic.h"

struct rdcu_srp {
    void (*ser_area)(u32 lin);
    void (*ser_request)(u32 lin);
    void (*ser_disable)(void);
    void (*ser_register)(void);
    int (*ser_take)(int failed);
    void (*ser_lost_host)(struct RdcuHost *host);
#if RDCU_API_V09
    unsigned short (*ser_list)(struct rdcu_apireq *r, void *buf);
    unsigned short (*ser_rate)(struct rdcu_apireq *r);
    void (*ser_poll)(volatile u32 *poll);
    int (*ser_serving)(void);
    void (*ser_stopping)(struct RdcuHost *host, int gone);
    void (*ser_present)(struct RdcuHost *host, struct RdcuDev *dev, int complete);
    void (*ser_restarted)(struct RdcuHost *host, int usable);
    void (*ser_discovery)(unsigned window_ms);
#endif
};

/* Before the first use of the part: own is rdcu_params' own word. */
void rdcu_srp_load(unsigned own);

#endif /* RDCUSRBP_H */
