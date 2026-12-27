/* rdcutbo.h - RDCUCORE.BIN: the second options word's switches, to the two
   settings tables (rdcutbo.c; design record 0034, section 6; roadmap tasks
   10.6 and 10.8).

   Written new in rdc-usb-dos; not from WINUSB. Plain C types only. */
#ifndef RDCUTBO_H
#define RDCUTBO_H

/* The second options word's bits, WINUSB's (its winstor.asm 91-94; the
   shell's optab2 and rdcutest.h's OPT2_*). */
#define RDCU_TBO_NOTB       0x0001u /* /NOTB: no host interface gets a handle */
#define RDCU_TBO_NOTBPCIE   0x0002u /* /NOTBPCIE: no PCI Express tunnel */
#define RDCU_TBO_NOTBUSB    0x0004u /* /NOTBUSB: no USB3 tunnel */
#define RDCU_TBO_PCIHP      0x0008u /* /PCIHP: every hot plug capable port granted */

/* The two settings tables' sizes, indices and defaults, as rdc-usb-core's
   rdcutbt.h has them; the connection manager's defaults are its cm_vals.h's. */
#define RDCU_TBO_CM_COUNT           13u    /* RDCU_TBT_SET_COUNT (the table's version 2) */
#define RDCU_TBO_CM_USB3_TUNNEL     5u     /* RDCU_TBT_SET_USB3_TUNNEL */
#define RDCU_TBO_CM_USB3_DEFAULT    1u
#define RDCU_TBO_CM_PCIE_TUNNEL     12u    /* RDCU_TBT_SET_PCIE_TUNNEL */
#define RDCU_TBO_CM_PCIE_DEFAULT    1u     /* RDCU_TBT_SET_PCIE_TUNNEL_DEFAULT */
#define RDCU_TBO_PCIHP_COUNT        1u     /* RDCU_PCIHP_SET_COUNT */
#define RDCU_TBO_PCIHP_ENABLE       0u     /* RDCU_PCIHP_SET_ENABLE */
#define RDCU_TBO_PCIHP_ENABLE_DEFAULT 1u   /* RDCU_PCIHP_SET_ENABLE_DEFAULT */

struct rdcu_tbo {
    unsigned notb;                      /* 1: /NOTB */
    unsigned notbcie;                   /* 1: /NOTBPCIE */
    unsigned notbusb;                   /* 1: /NOTBUSB */
    unsigned pcihp;                     /* 1: /PCIHP */
    unsigned cm[RDCU_TBO_CM_COUNT];     /* the connection manager's settings, by index */
    unsigned pcihp_set[RDCU_TBO_PCIHP_COUNT]; /* the hot plug's settings, by index */
};

/* Fills *o from the second options word: the four flags, and the two
   settings tables at the core's defaults, RdcUsbCmUsb3Tunnel set 0 by
   /NOTBUSB and RdcUsbCmPcieTunnel set 0 by /NOTBPCIE (record 0034,
   section 11.7). */
void rdcu_tbo_settings(struct rdcu_tbo *o, unsigned opts2);

/* Sets the DOS host's four inputs from the shell's second options word. */
void rdcu_tbo_apply(unsigned opts2);

#endif
