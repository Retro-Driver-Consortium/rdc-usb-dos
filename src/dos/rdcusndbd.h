/* rdcusndbd.h - rdcuclb.c's names for the two class tables of the sound and
   MIDI part (design record 0055, section 6): a base unit may name no data of a
   part, so it takes each table by the address rdcusndbb.c holds. Given to
   rdcuclb.c by the build (wcc386 -fi), before the headers that declare them.

   Written new in rdc-usb-dos; not from WINUSB. */
#ifndef RDCUSNDBD_H
#define RDCUSNDBD_H

#define RdcuAuClass (*rdcu_snd_auclass)
#define RdcuMdClass (*rdcu_snd_mdclass)

#endif /* RDCUSNDBD_H */
