/* rdcuvprt.h - the optional parts the core has taken (design record 0010,
   section 23): src/vxd/rdcuvpart.c. */
#ifndef RDCUVPRT_H
#define RDCUVPRT_H

#include "rdcuvpart.h"
#include "rdcuhost.h"

/* The built-in parts' entries, where the build has them. */
const struct rdcu_vpart *rdcu_vser_part(const struct rdcu_vpart_core *core);
/* the DOS driver's serial area of so many bytes at its linear address, 0 where it
   serves none or what it names does not hold them */
RDCU_U32 rdcu_vxd_ser_area(RDCU_U32 bytes);
const struct rdcu_vpart *rdcu_vsnd_part(const struct rdcu_vpart_core *core);
const struct rdcu_vpart *rdcu_vcam_part(const struct rdcu_vpart_core *core);
void rdcu_vpart_load(void);             /* with the core's class rows registered */

/* The bus, device and function of a device's controller (src/vxd/rdcuvcls.c).
   1: found. Work stack. */
int rdcu_cls_dev_bdf(RDCU_DEV *dev, RDCU_U32 *bdf);

/* 1: the part is taken and its start returned zero. */
int rdcu_vpart_add(rdcu_vpart_entry_fn entry);
/* The part that answers a request's function, or 0. */
const struct rdcu_vpart *rdcu_vpart_of(const struct rdcu_apireq *r);
/* 1: the request's buf is a ring a program keeps, which is mapped and not copied. */
int rdcu_vpart_ringed(const struct rdcu_apireq *r);
/* The place of a machine that is about to call a part, kept until the parts were
   told of its end. 0: no place, or its handle's last owner is not told yet. */
int rdcu_vpart_user(unsigned long vm);
unsigned short rdcu_vpart_call(const struct rdcu_vpart *part, struct rdcu_apireq *r, void *buf,
                               const struct rdcu_vcaller *c);
unsigned rdcu_vpart_held(void);                 /* the parts taken */
int rdcu_vpart_vm_gone(unsigned long vm);       /* any context: told at the next pass; 0: it called no part */
/* The ring of the call about to be served, locked by the caller; 1 from the
   second when the part kept it, and it is then the core's to unlock. */
void rdcu_vpart_ring(unsigned long vm, unsigned long farptr, unsigned long linear, unsigned long bytes);
int rdcu_vpart_ring_taken(unsigned long vm);
/* The machine ends before a part mapped its ring: unlocked while its memory is there. */
void rdcu_vpart_ring_drop(unsigned long vm);
void rdcu_vpart_service(unsigned long now_ms);  /* work stack */
void rdcu_vpart_lost(void);                     /* a fatal exit, any context */
void rdcu_vpart_stop(int fatal);                /* work stack; once for each part */

#endif
