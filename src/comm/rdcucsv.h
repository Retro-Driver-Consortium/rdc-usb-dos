/* Win16 COMM task endpoint (design record 0016, section 14.5). */
#ifndef RDCUCSV_H
#define RDCUCSV_H

#define RDCU_CSV_EXE     "RDCUCSV.EXE"
#define RDCU_CSV_BROKER  "RDCUCommBroker"
#define RDCU_CSV_WINDOW  "RDCUCommService"
#define RDCU_CSV_CLAIM   0x0400
#define RDCU_CSV_SERIAL  0x0401
#define RDCU_CSV_WAKE    0x0402
#define RDCU_CSV_STOP    0x0403
#define RDCU_CSV_RETIRE  0x0404
#define RDCU_CSV_CHECK   0x0405
#define RDCU_CSV_ENTRY   101
#define RDCU_CSV_PROBE   0
/* Other action words carry a nonzero wake number. */
#define RDCU_CSV_ACK     0x8000u
#define RDCU_CSV_LOST    RDCU_CSV_ACK
#define RDCU_CSV_WAKE_MAX 0x7fffu
#define RDCU_CSV_WAIT_MS  2000UL
#define RDCU_CSV_YIELDS   4096u
#define RDCU_CSV_WAKE_AGE 16u
#define RDCU_CSV_BURST    4u

#define RDCU_CSV_STOP_NONE    0
#define RDCU_CSV_STOP_CLOSE   1
#define RDCU_CSV_STOP_UNLOAD  2

#endif
