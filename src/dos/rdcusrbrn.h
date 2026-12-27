/* rdcusrbrn.h - the serial part's own names for its entries (design record
   0055, section 6), so that the names the base calls are the base's
   (rdcusrbb.c). Given to rdcusrg.c and rdcusrbp.c by the build (wcc386 -fi);
   the host tests of the part do not use it.

   Written new in rdc-usb-dos; not from WINUSB. */
#ifndef RDCUSRBRN_H
#define RDCUSRBRN_H

#define rdcu_ser_area          rdcux_ser_area
#define rdcu_ser_request       rdcux_ser_request
#define rdcu_ser_disable       rdcux_ser_disable
#define rdcu_ser_register      rdcux_ser_register
#define rdcu_ser_take          rdcux_ser_take
#define rdcu_ser_lost_host     rdcux_ser_lost_host
#define rdcu_ser_list          rdcux_ser_list
#define rdcu_ser_rate          rdcux_ser_rate
#define rdcu_ser_poll          rdcux_ser_poll
#define rdcu_ser_serving       rdcux_ser_serving
#define rdcu_ser_stopping      rdcux_ser_stopping
#define rdcu_ser_present       rdcux_ser_present
#define rdcu_ser_restarted     rdcux_ser_restarted
#define rdcu_ser_discovery     rdcux_ser_discovery

#endif /* RDCUSRBRN_H */
