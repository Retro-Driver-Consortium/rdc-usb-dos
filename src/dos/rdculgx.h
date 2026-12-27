/* rdculgx.h - RDCUCORE.BIN: the DOS host's log on rdc-usb-core's text ring
   and export (src/dos/rdculgx.c; design record 0007, section 16; rdc-usb-core's
   design records 0037 and 0060, section 8).

   Written new in rdc-usb-dos. Names no type of the core's, so that
   rdcuapid.c, whose answer codes are the interface's (rdcuapi.h), calls it
   without the core's rdcuhost.h. */
#ifndef RDCULGX_H
#define RDCULGX_H

/* RDCU_FN_LOG: the oldest whole lines held that fit in max bytes, oldest
   first, copied into out; the bytes copied (0 with no ring yet) */
unsigned long rdcu_lgx_read(char *out, unsigned long max);

/* RDCU_FN_LOGX: the export image of the text ring into out, at most max
   bytes, in mode 0 (the newest lines that fit), 1 (from the cursor epoch,
   next: an earlier answer's text entry's words) or 2 (from the oldest line
   held); *got the bytes written. RDCU_LGX_OK, RDCU_LGX_PARAM (the core
   refused the ask: a cursor with no ring yet), RDCU_LGX_FAILED (any other
   refusal); nothing written but on RDCU_LGX_OK. */
#define RDCU_LGX_OK         0
#define RDCU_LGX_PARAM      1
#define RDCU_LGX_FAILED     2
int rdcu_lgx_export(unsigned long mode, unsigned long epoch, unsigned long next, unsigned char *out,
                    unsigned long max, unsigned long *got);

#endif
