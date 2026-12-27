/* rdcurtc.h - RDCUCORE.BIN: the real-time clock's cross-check of the PIT clock
   (rdcurtc.c).

   Written new in rdc-usb-dos (design record 0002, section 4.22); not from
   WINUSB. Included by the image's files and by the build host's model
   (tests/dos-host/rtcmodel.c); u32 comes from the includer. */
#ifndef RDCURTC_H
#define RDCURTC_H

/* where the call into the image came from: the shell's poll_from (rdcures.inc,
   st_block), written by int08, int28, poll16 and rdcu_fp_poll before do_poll */
#define RDCU_FROM_TIMER 0u      /* INT 08h */
#define RDCU_FROM_IDLE  1u      /* INT 28h, or the INT 16h hook */
#define RDCU_FROM_RTC   2u      /* the RTC's periodic interrupt (/RTC) */

struct rdcu_rtc_stats {
    u32 reads;                  /* readings made */
    u32 idle_reads;             /* of them, from an idle point */
    u32 uip;                    /* deferred: an update in progress, or the two seconds different */
    u32 set;                    /* deferred: register B's SET bit */
    u32 bad;                    /* deferred: unreadable (register A's divider, the format) */
    u32 still;                  /* readings taken as unreadable: the time not advancing */
    u32 peeked;                 /* deferred by the look at the interrupted code */
    u32 forced;                 /* made although the look found a pattern (the fourth timer call) */
    u32 dropped;                /* due readings not made in time */
    u32 restarts;               /* readings made the new base with nothing judged */
    u32 windows;                /* windows judged */
    u32 ahead;                  /* windows ahead */
    u32 behind;                 /* windows behind */
    u32 fast;                   /* a faster rate detected: three windows ahead in a row */
    u32 off;                    /* the check turned off: eight unreadable, or eight not advancing */
    u32 clk_max;                /* the longest call of the check, PIT input clocks */
};
extern struct rdcu_rtc_stats rdcu_rtc;

void rdcu_rtc_start(void);      /* INIT, and RDCU_TA_START: the next reading a new base */
/* a call of the timer entry with RDCU_TA_HOOK, after the clock's first reading;
   from: RDCU_FROM_; ss, sp: the stack do_poll was entered on (irq_ss, irq_sp) */
void rdcu_rtc_poll(u32 from, u32 ss, u32 sp);
/* /NORTCCHK, at INIT on the PIT path (roadmap question 172): the check off for
   the load, logged; no port is accessed for it after this */
void rdcu_rtc_off(void);

#ifdef RDCU_RTC_MODEL
u32 rdcu_rtc_due(void);         /* the model's: T in ms at which the next reading is due */
u32 rdcu_rtc_last_r(void);      /* the model's: R of the last reading made */
void rdcu_rtc_reset(void);      /* the model's: a fresh load */
#endif

#endif
