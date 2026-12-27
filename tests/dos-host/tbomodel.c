/* tbomodel.c - src/dos/rdcutbo.c against the switches of the second options
   word (design record 0034, section 6; roadmap tasks 10.6 and 10.8).

   Written new in rdc-usb-dos; test code, not a driver of this project. Built
   for the build host with rdcutbo.c alone, which reads nothing and writes
   nothing but its argument. Each case fills the settings from a word of
   switches and checks the four flags and the two tables; a failed check
   prints FAILED and the run exits 1. */
#include <stdio.h>
#include <string.h>
#include "rdcutbo.h"

static unsigned checks, failures;

static void check(int ok, const char *what)
{
    checks++;
    if (!ok) {
        failures++;
        printf("FAILED: %s\n", what);
    }
}

/* the connection manager's defaults, as rdc-usb-core's cm_vals.h gives them */
static const unsigned cm_default[RDCU_TBO_CM_COUNT] = {
    1, 1, 200, 5000, 10000, 1, 1, 0, 0, 1, 1, 1,
    1                                   /* RdcUsbCmPcieTunnel (the table's version 2) */
};

static void expect_defaults(const struct rdcu_tbo *o)
{
    unsigned i;

    for (i = 0; i < RDCU_TBO_CM_COUNT; i++) {
        check(o->cm[i] == cm_default[i], "a connection manager default");
    }
    check(o->pcihp_set[RDCU_TBO_PCIHP_ENABLE] == RDCU_TBO_PCIHP_ENABLE_DEFAULT,
          "the hot plug's enable default");
}

static void fill(struct rdcu_tbo *o, unsigned opts2)
{
    memset(o, 0xA5, sizeof(*o));
    rdcu_tbo_settings(o, opts2);
}

int main(void)
{
    struct rdcu_tbo o;

    /* no switch: every flag off, both tables at the defaults */
    fill(&o, 0);
    check(o.notb == 0 && o.notbcie == 0 && o.notbusb == 0 && o.pcihp == 0,
          "no switch: no flag");
    expect_defaults(&o);

    /* /NOTB */
    fill(&o, RDCU_TBO_NOTB);
    check(o.notb == 1 && o.notbcie == 0 && o.notbusb == 0 && o.pcihp == 0,
          "/NOTB: its flag alone");
    expect_defaults(&o);

    /* /NOTBPCIE: RdcUsbCmPcieTunnel 0, the rest default (lane D0b) */
    fill(&o, RDCU_TBO_NOTBPCIE);
    check(o.notbcie == 1 && o.notb == 0 && o.notbusb == 0 && o.pcihp == 0,
          "/NOTBPCIE: its flag alone");
    check(o.cm[RDCU_TBO_CM_PCIE_TUNNEL] == 0, "/NOTBPCIE: the PCI Express tunnel off");
    check(o.cm[0] == cm_default[0] && o.cm[1] == cm_default[1] &&
          o.cm[2] == cm_default[2] && o.cm[3] == cm_default[3] &&
          o.cm[4] == cm_default[4] && o.cm[5] == cm_default[5] &&
          o.cm[6] == cm_default[6] && o.cm[7] == cm_default[7] &&
          o.cm[8] == cm_default[8] && o.cm[9] == cm_default[9] &&
          o.cm[10] == cm_default[10] && o.cm[11] == cm_default[11],
          "/NOTBPCIE: the other settings stay default");
    check(o.pcihp_set[RDCU_TBO_PCIHP_ENABLE] == RDCU_TBO_PCIHP_ENABLE_DEFAULT,
          "/NOTBPCIE: the hot plug's enable stays default");

    /* /NOTBUSB: RdcUsbCmUsb3Tunnel 0, the rest default */
    fill(&o, RDCU_TBO_NOTBUSB);
    check(o.notbusb == 1 && o.notb == 0 && o.notbcie == 0 && o.pcihp == 0,
          "/NOTBUSB: its flag alone");
    check(o.cm[RDCU_TBO_CM_USB3_TUNNEL] == 0, "/NOTBUSB: the USB3 tunnel off");
    check(o.cm[0] == cm_default[0] && o.cm[1] == cm_default[1] &&
          o.cm[2] == cm_default[2] && o.cm[3] == cm_default[3] &&
          o.cm[4] == cm_default[4] && o.cm[6] == cm_default[6] &&
          o.cm[7] == cm_default[7] && o.cm[8] == cm_default[8] &&
          o.cm[9] == cm_default[9] && o.cm[10] == cm_default[10] &&
          o.cm[11] == cm_default[11] && o.cm[12] == cm_default[12],
          "/NOTBUSB: the other settings stay default");
    check(o.pcihp_set[RDCU_TBO_PCIHP_ENABLE] == RDCU_TBO_PCIHP_ENABLE_DEFAULT,
          "/NOTBUSB: the hot plug's enable stays default");

    /* /PCIHP */
    fill(&o, RDCU_TBO_PCIHP);
    check(o.pcihp == 1 && o.notb == 0 && o.notbcie == 0 && o.notbusb == 0,
          "/PCIHP: its flag alone");
    expect_defaults(&o);

    /* all four together */
    fill(&o, RDCU_TBO_NOTB | RDCU_TBO_NOTBPCIE | RDCU_TBO_NOTBUSB | RDCU_TBO_PCIHP);
    check(o.notb == 1 && o.notbcie == 1 && o.notbusb == 1 && o.pcihp == 1,
          "all four: every flag set");
    check(o.cm[RDCU_TBO_CM_USB3_TUNNEL] == 0, "all four: the USB3 tunnel off");
    check(o.cm[RDCU_TBO_CM_PCIE_TUNNEL] == 0, "all four: the PCI Express tunnel off");

    /* /NOTB with /PCIHP: the grant's rule, not a setting */
    fill(&o, RDCU_TBO_NOTB | RDCU_TBO_PCIHP);
    check(o.notb == 1 && o.pcihp == 1, "/NOTB with /PCIHP: both flags");

    /* a bit the shell has no switch for is passed over */
    fill(&o, 0xFFF0u);
    check(o.notb == 0 && o.notbcie == 0 && o.notbusb == 0 && o.pcihp == 0,
          "an unknown bit: no flag");
    expect_defaults(&o);

    printf("tbomodel: %u checks, %u failures\n", checks, failures);
    return failures ? 1 : 0;
}
