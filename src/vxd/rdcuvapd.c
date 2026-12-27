/* rdcuvapd.c - the programming interface's dispatch as the enhanced mode VxD has
   it (design record 0010, section 24): src/common/rdcuapi.c built with
   RDCU_API_VXD. A unit of its own, since the sound part links the same file in
   another form (RDCU_API_SOUND_ONLY) and each needs its object.

   Written new in rdc-usb-dos; not from WINUSB. */
#include "../common/rdcuapi.c"
