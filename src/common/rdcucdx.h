/* rdcucdx.h - the MSCDEX half (rdcucdx.c, WINUSB's cdrom.c arrived): the unit
   record and what the half gives the CD link (rdcucdl.c) and the interface's call.

   Written new in rdc-usb-dos (design record 0011, section 4); WINUSB's struct
   cdrom and its declarations in core.h (205-213) are its counterparts. The drive's
   state is rdc-usb-function-drivers' RDCU_CD, the first field of the unit record, so
   that the CD core's pointer to the drive is the unit record's; the head's
   position (WINUSB's head) and the block device are the body's. */
#ifndef RDCUCDX_H
#define RDCUCDX_H

#include "rdcublk.h"
#include "rdcucdif.h"

#define RDCU_CD_UNITS   8           /* the CD device's units, WINUSB's MAXCD */

struct cdrom {                      /* the unit record */
    RDCU_CD c;                      /* first: the CD core's drive */
    struct blkdev bd;               /* cdrom set, no drive letter */
    u32 head;                       /* the last position, for IOCTL input 1 (HSG) */
    u32 refused;                    /* the enhanced mode VxD: the medium change a read was refused for, its count plus one */
};
#define CD_UNIT(cd)     ((struct cdrom *)(cd))

/* the drive of a CD slot taken as unit `unit`, its state set and its block
   device's identity, model and serial filled by the link: the unit, or -1 when
   that unit is in use or out of range */
int cd_register(struct cdrom *cd, int unit);
void cd_unregister(struct blkdev *d);       /* the drive gone; its memory the link's */
int cd_count(void);                         /* units up to the highest in use */
struct blkdev *cd_unit(int u);              /* the drive of unit u, NULL none */
int cd_dos_request(u8 *pkt);                /* a DOS request header, its status set */

#endif
