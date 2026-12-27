/* rdcuosn.h - RDCUCORE.BIN on rdc-usb-core's host contract: the names of the
   interim seam that this host's own class side keeps in its text, given by
   this host on the contract (design record 0002, section 4.47.3).

   Written new in rdc-usb-dos. Included only by the contract build
   (RDCU_ON_CONTRACT), in place of rdc-usb-core's usbnt.h, by the storage
   side (rdcustor.c and the files it includes: rdcufl.c, rdcuhold.c, rdcubm.c,
   rdcurw.c, rdcuej.c), the CD link (src/common/rdcucdl.c), the HID side
   (rdcuhid.c) and the interface's side (rdcuapid.c), after rdcuhost.h and,
   where the unit has it, rdc-usb-function-drivers' rdcumssc.h, whose contract
   form (rdcumssn.h) already gives the statuses, the log's levels, the byte
   reads and the slot layer's own names of UsbMemCpy, UsbMemSet, UsbMemCmp,
   UsbLog, OsTimeMs and OsGetConfig (the last the only way a unit here asks
   a setting, through the twin: rdcustor.c's test build); each name below is
   given only where that header has not given it.

   Every name is this host's, none the seam's symbol: usbnt.h is the
   core's internal header; its seam declarations go at rdc-usb-core's record
   0056, step 11, while its contract form remains. The event is the
   contract's RDCU_EVENT laid out as this host's (rdcuos.c); its waits are
   rdcuos.c's, parked on the work stack, with no controller's cancel word,
   as the seam's were; the formatting and the walk of descriptors are
   rdc-usb-function-drivers' helpers (src/common/rdcuclut.h), which the class
   side links. */
#ifndef RDCUOSN_H
#define RDCUOSN_H


#include <stdarg.h>
#include "rdcucpu.h"
#include "rdcuclut.h"

void *rdcu_heap_alloc(u32 size);              /* rdcuos.c: zeroed; NULL when the heap is full */
void rdcu_heap_free(void *p);
u32 rdcu_ms(void);                            /* rdcutest.c: the time base, ms */

/* the statuses and the log's levels, the seam's values, where rdcumssn.h has not given them */
#ifndef USB_OK
#define USB_OK              0
#define USB_ERR_STALL       (-1)
#define USB_ERR_IO          (-2)
#define USB_ERR_TIMEOUT     (-3)
#define USB_ERR_ABORTED     (-4)
#define USB_ERR_NODEV       (-5)
#define USB_ERR_NOMEM       (-6)
#define USB_ERR_PARAM       (-7)
#define USB_ERR_BABBLE      (-8)
#define USB_ERR_BUSY        (-9)
#endif
#ifndef LOG_ERR
#define LOG_ERR             1
#define LOG_INFO            2
#define LOG_DBG             3
#define LOG_TRACE           4
#endif

/* USB 2.0, table 9-5 and section 9.6.5: the interface descriptor's type and the mass
   storage class code (USB Mass Storage Class Specification Overview 1.4, section 1) */
#define USB_DT_INTERFACE    0x04
#define USB_CLASS_MSC       0x08

#define OS_ASSERT(name, cond)       typedef char name[(cond) ? 1 : -1]

/* memory: the heap, zeroed */
#define OsAlloc(size)       rdcu_heap_alloc((u32)(size))
#define OsFree(p)           rdcu_heap_free(p)

/* the events and the waits (rdcuos.c): a flag in RDCU_EVENT's storage; the wait
   parks on the work stack, served inline elsewhere, with no cancel word */
typedef RDCU_EVENT OS_EVENT;
void rdcu_ev_init(void *ev);
void rdcu_ev_set(void *ev);
int rdcu_ev_wait(void *ev, u32 ms);     /* 1 signalled, 0 the time passed */
void rdcu_sleep_ms(u32 ms);
#define OsEventInit(ev)         rdcu_ev_init(ev)
#define OsEventSet(ev)          rdcu_ev_set(ev)
#define OsEventWait(ev, ms)     rdcu_ev_wait((ev), (u32)(ms))
#define OsSleepMs(ms)           rdcu_sleep_ms((u32)(ms))
#ifndef OsTimeMs
#define OsTimeMs()              rdcu_ms()
#endif

/* a line of the log at a level, formatted as the class helpers format it: LOG_DBG
   and LOG_TRACE only with /D, as the seam's level was set (rdcuos.c) */
void rdcu_logf(u32 level, const char *fmt, ...);
#ifndef UsbLog
#define UsbLog                  rdcu_logf
#endif

/* formatting and the walk of a configuration's descriptors */
#define UsbVFormat              RdcuClUtFormatV
#define UsbFormat               RdcuClUtFormat
#define UsbNextDesc             RdcuClUtNextDesc
#ifndef UsbMemCpy
#define UsbMemCpy               RdcuClUtCopy
#define UsbMemSet(d, v, n)      RdcuClUtSet((d), (UCHAR)(v), (n))
#define UsbMemCmp               RdcuClUtCompare
#endif

/* one pass of the worker: the controllers' work entries, then the class side's
   service (rdcuusbc.c), as the seam's UsbWorkerIteration */
void rdcu_usb_pass(void);
#define UsbWorkerIteration      rdcu_usb_pass

#endif
