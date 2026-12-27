/* rdcutbo.c - RDCUCORE.BIN: the second options word's switches, to the two
   settings tables (design record 0034, section 6; roadmap tasks 10.6 and
   10.8).

   Written new in rdc-usb-dos; not from WINUSB. WINUSB 1.2's second options
   word and its table (src/dos/winstor.asm 91-94 and 4886-4895) were read for
   the bits and the names, which the shell carries; this file turns the word
   the shell parsed into the settings the connection manager and the hot plug
   take (rdcutbt.h's two tables), and into the flags the grant and the start
   read.

   The translation reads only the caller's word. The settings' indices and
   defaults are rdc-usb-core's: RDCU_TBT_SET_* with the
   defaults its cm_vals.h gives them, and RDCU_PCIHP_SET_ENABLE_DEFAULT.
   /NOTBPCIE's software half is the core's RDCU_TBT_SET_PCIE_TUNNEL (its
   settings table's version 2, contract 0.17; record 0034, sections 7.2 and
   11.7), set 0 by it and at its default, 1, otherwise. Its firmware half,
   the ports not granted under the firmware's connection manager (question
   824), is not in this file. */
#include "rdcutbo.h"
#include "rdcuplt.h"

int rdcu_tb_notb, rdcu_tb_pcihp, rdcu_tb_notbpcie, rdcu_tb_notbusb;

void rdcu_tbo_settings(struct rdcu_tbo *o, unsigned opts2)
{
    o->notb = (opts2 & RDCU_TBO_NOTB) != 0;
    o->notbcie = (opts2 & RDCU_TBO_NOTBPCIE) != 0;
    o->notbusb = (opts2 & RDCU_TBO_NOTBUSB) != 0;
    o->pcihp = (opts2 & RDCU_TBO_PCIHP) != 0;
    /* the connection manager's settings at the core's defaults (cm_vals.h) */
    o->cm[0] = 1;                       /* RdcUsbCmMode: automatic */
    o->cm[1] = 1;                       /* RdcUsbCmApprove */
    o->cm[2] = 200;                     /* RdcUsbCmPollIdleMs */
    o->cm[3] = 5000;                    /* RdcUsbCmCmdTimeoutMs */
    o->cm[4] = 10000;                   /* RdcUsbCmApproveTimeoutMs */
    o->cm[RDCU_TBO_CM_USB3_TUNNEL] = RDCU_TBO_CM_USB3_DEFAULT;
    o->cm[6] = 1;                       /* RdcUsbCmLaneBonding */
    o->cm[7] = 0;                       /* RdcUsbCmPreOsCleanup */
    o->cm[8] = 0;                       /* RdcUsbCmAsmediaPcie7Credits */
    o->cm[9] = 1;                       /* RdcUsbCmUsb4V2 */
    o->cm[10] = 1;                      /* RdcUsbCmGen4LinkRecovery */
    o->cm[11] = 1;                      /* RdcUsbCmSleepEntry */
    o->cm[RDCU_TBO_CM_PCIE_TUNNEL] = RDCU_TBO_CM_PCIE_DEFAULT;
    if (o->notbusb) {
        o->cm[RDCU_TBO_CM_USB3_TUNNEL] = 0;    /* /NOTBUSB: RdcUsbCmUsb3Tunnel 0 */
    }
    if (o->notbcie) {
        o->cm[RDCU_TBO_CM_PCIE_TUNNEL] = 0;    /* /NOTBPCIE: RdcUsbCmPcieTunnel 0 */
    }
    /* the hot plug's settings at the core's default */
    o->pcihp_set[RDCU_TBO_PCIHP_ENABLE] = RDCU_TBO_PCIHP_ENABLE_DEFAULT;
}

void rdcu_tbo_apply(unsigned opts2)
{
    struct rdcu_tbo o;
    rdcu_tbo_settings(&o, opts2);
    rdcu_tb_notb = o.notb;
    rdcu_tb_notbpcie = o.notbcie;
    rdcu_tb_notbusb = o.notbusb;
    rdcu_tb_pcihp = o.pcihp;
}
