/* Phase 7 executor interface for the future controller lifecycles. */
#ifndef RDCUVEXE_H
#define RDCUVEXE_H

#include "rdcvlib.h"
#include "rdcuhost.h"

#define RDCU_VXD_CONTROLLERS 8
#define RDCU_VXD_HEARTBEAT 10
#define RDCU_VXD_SLICE 2

void rdcu_exec_init(void);
#ifdef RDCU_TEST_TRANSFER
void rdcu_exec_figures(void);
#endif
void rdcu_exec_end_poll(unsigned slot);
int rdcu_exec_detach(unsigned slot);
void rdcu_stop_work(void);
#ifdef RDCU_TEST_HOLD
/* A test build alone (never shipped): what a guest reading holds back, read from 0040:00F0 at
   Device_Init. 1 the stop's work never ends, 2 a controller is reported failed while running,
   3 one pass comes late, 4 the image declines, 5 Device_Init leaves the offer unanswered,
   6 the probe (rdcuvprb.h), 7 the offer stays Prepared and no controller is started, 8 as 2, and
   neither the halt nor the fence is made or proved, 9 the mouse callback's switch to protected mode is refused three times at
   each release that is owed to Windows, and the pointer changes owner inside the first callback with the right button down
   (rdcuvinb.c), 10 the preparation fails after its last step, before any controller is touched, 11 VPICD
   refuses the line. Each but 6 writes "RDCU TEST HOLD n" to the log where it takes effect, for the reading to hold
   its results to that moment. */
extern unsigned char rdcu_test_hold;
/* A log line with a figure, eight hex digits. */
void rdcu_hold_figure(const char *name, u32 value);
#endif
/* All controllers share the resident executor stack.
 * Bind RdcuCtlWork and RdcuCtlDeferred after the controller starts.
 * The publication functions take an attached slot. Indices
 * outside the table are ignored by publishers and cannot power.
 */
int rdcu_exec_attach(unsigned slot, RDCU_CTL *ctl, const RDCU_STARTED *started,
                     RDCU_U32 (*work)(RDCU_CTL *, RDCU_U32 *),
                     void (*deferred)(RDCU_CTL *));
void rdcu_exec_wake(unsigned slot);
/* While a program waits for a disk request the controllers are looked at each
   millisecond: a request has several steps, and each would wait a heartbeat. */
void rdcu_exec_hurry(int on);
void rdcu_exec_kick(unsigned slot);
void rdcu_exec_defer(unsigned slot, u32 ms);
void rdcu_exec_cancel(unsigned slot, u32 reason);
int rdcu_exec_can_power(unsigned slot);
/* What the count of RdcuSvcClockMs or rdcv_ms must pass for ms of time. Without the time
   stamp counter it may catch up one timer period, 54.93 ms, inside the wait. */
u32 rdcu_clock_span(u32 ms);
u32 rdcu_exec_wait(RDCV_EVENT *event, int consume, u32 ms, const volatile u32 *cancel);

#endif
