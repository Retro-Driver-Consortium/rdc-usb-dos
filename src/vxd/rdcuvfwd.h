/* The descriptors of DOS's device requests forwarded to the enhanced mode
 * VxD (design record 0010, section 21.2): which bytes of the caller's memory
 * a request reads and writes. No VMM call and no caller memory here.
 */
#ifndef RDCUVFWD_H
#define RDCUVFWD_H

/* Access, as the caller's memory sees it. */
#define RDCU_FWD_IN  1u
#define RDCU_FWD_OUT 2u

#define RDCU_FWD_PACKET 32u     /* the snapshot of a device request */
#define RDCU_FWD_FIELDS 3u
#define RDCU_FWD_PAYLOAD_MAX 65536u
#define RDCU_FWD_SECTOR 512u    /* the block layer shows DOS no other size */

/* The driver's own resident part, which no request may read a sector into. */
typedef struct {
    unsigned int resident_linear, resident_bytes;
} RDCU_FWD_LIMITS;

typedef struct {
    unsigned int offset, bytes;
} RDCU_FWD_FIELD;

/* The caller's data, and the packet's fields the answer may store. Nothing
 * else of the packet is written back.
 */
typedef struct {
    unsigned int linear, bytes, access, fields;
    RDCU_FWD_FIELD field[RDCU_FWD_FIELDS];
} RDCU_FWD_PLAN;

unsigned int rdcu_fwd_linear(unsigned int farptr);
int rdcu_fwd_span(const RDCU_FWD_LIMITS *limits, unsigned int linear,
                  unsigned int bytes, unsigned int access);
int rdcu_fwd_plan(const RDCU_FWD_LIMITS *limits, const unsigned char *packet,
                  RDCU_FWD_PLAN *plan);
unsigned int rdcu_fwd_dos_status(int error);

/* The requests of the CD device (RDCUCD.SYS): the bytes of the packet each
 * command has fields in, and the bytes of an IOCTL's control block by its code.
 */
#define RDCU_FWD_CD_IOCTL_IN  3u
#define RDCU_FWD_CD_IOCTL_OUT 12u
#define RDCU_FWD_CD_READ      128u
#define RDCU_FWD_CD_CHANGED   9u    /* IOCTL input 9: did the medium change? */
unsigned int rdcu_fwd_cd_packet(unsigned int command);
unsigned int rdcu_fwd_cd_block(unsigned int command, unsigned int code);

#endif
