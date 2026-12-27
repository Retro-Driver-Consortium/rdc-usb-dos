/* rtcmodel.h - the build host's model of the MC146818 real-time clock's ports
   and of the first megabyte, for src/dos/rdcurtc.c built with RDCU_RTC_MODEL
   defined.

   Written new in rdc-usb-dos (design record 0002, section 4.22); test code,
   not a driver of this project. */
#ifndef RTCMODEL_H
#define RTCMODEL_H

u32 rtc_inb(u32 port);
void rtc_outb(u32 port, u32 v);
u8 rtc_peek(u32 lin);

#endif
