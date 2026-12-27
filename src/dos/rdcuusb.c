/* rdcuusb.c - RDCUCORE.BIN: rdc-usb-core's UHCI, OHCI, EHCI and interim xHCI
   cores and common code driven from the timer entry, on its host contract
   (record 0002, sections 4.3 to 4.6 and 4.47 to 4.47.5).

   Written new in rdc-usb-dos (design record 0002, sections 4.3 and 4.4); not
   from WINUSB. The file is rdcuusbc.c, which it includes: the work stack and
   its park, the timer entry's schedule, the shell's calls, the controllers
   through rdcuhcc.c, the class side, and design record 0034's units. Its form
   on rdc-usb-core's interim seam (the one worker of the seam, UsbInit and the
   seam's lifecycle) was removed with the seam (section 4.47.5). */
#include "rdcuusbc.c"
