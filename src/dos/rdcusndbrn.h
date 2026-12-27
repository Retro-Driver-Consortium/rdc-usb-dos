/* rdcusndbrn.h - the sound and MIDI part's own names for its entries (design record
   0055, section 6), so that the names the base calls are the base's
   (rdcusndbb.c). Given to the part's units by the build (wcc386 -fi); the host
   tests of those units do not use it.

   Written new in rdc-usb-dos; not from WINUSB. */
#ifndef RDCUSNDBRN_H
#define RDCUSNDBRN_H

#define RdcuAuBrAttach       rdcux_RdcuAuBrAttach
#define RdcuAuBrDetach       rdcux_RdcuAuBrDetach
#define RdcuAuBrWork         rdcux_RdcuAuBrWork
#define RdcuAuClMixer        rdcux_RdcuAuClMixer
#define RdcuAuMbAttach       rdcux_RdcuAuMbAttach
#define RdcuAuMbDetach       rdcux_RdcuAuMbDetach
#define RdcuAuMbWork         rdcux_RdcuAuMbWork
#define RdcuUac1Parse        rdcux_RdcuUac1Parse
#define RdcuUac3Function     rdcux_RdcuUac3Function
#define RdcuUacFunction      rdcux_RdcuUacFunction
#define RdcuUacVersion       rdcux_RdcuUacVersion
#define adev_get             rdcux_adev_get
#define aeng_busy            rdcux_aeng_busy
#define aeng_ctl             rdcux_aeng_ctl
#define aeng_dev_midi        rdcux_aeng_dev_midi
#define aeng_init            rdcux_aeng_init
#define aeng_mix             rdcux_aeng_mix
#define aeng_open            rdcux_aeng_open
#define aeng_poll            rdcux_aeng_poll
#define aeng_set             rdcux_aeng_set
#define aeng_shutdown        rdcux_aeng_shutdown

#endif /* RDCUSNDBRN_H */
