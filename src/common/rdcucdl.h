/* rdcucdl.h - the CD link (rdcucdl.c): what it gives its host.

   Written new in rdc-usb-dos (design record 0011, section 3). The host calls the
   watch in work context after each pass of its worker, beside its disks' watch,
   and serves the CD device's requests (rdcucdx.c, cd_dos_request) in its worker. */
#ifndef RDCUCDL_H
#define RDCUCDL_H

void rdcu_cd_watch(void);                               /* the storage core's CD slots against the units */
unsigned rdcu_cd_device(int unit);                      /* its drive's device, the id of RDCU_FN_USBTREE; 0 none */
void rdcu_cd_figures(const char *when);                 /* the link's counts, into the log */
void rdcu_cd_summary(void (*say)(const char *fmt, ...));    /* the CD drives at loading */

#endif
