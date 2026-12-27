/* pitmodel.h - the build host's model of PIT channel 0 and IRQ0's bits in the
   PIC, for src/dos/rdcupit.c built with RDCU_PIT_MODEL defined.

   Written new in rdc-usb-dos (design record 0002, section 4.4); test code, not
   a driver of this project. */
#ifndef PITMODEL_H
#define PITMODEL_H

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned long u32;
typedef signed long s32;

u32 pit_inb(u32 port);
void pit_outb(u32 port, u32 v);
void rdcu_log(const char *s);
void rdcu_logu(u32 v);

#endif
