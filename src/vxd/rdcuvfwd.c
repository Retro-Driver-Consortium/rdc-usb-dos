/* The descriptors of DOS's device requests forwarded to the enhanced mode
 * VxD. Design record 0010, section 21.2.
 *
 * Every span comes from the request layouts of the block layer
 * (src/common/rdcublk.c) and from the snapshot of the packet the caller took
 * once, so that a packet changed meanwhile selects nothing else.
 */

#include "rdcuvfwd.h"
#undef RDCU_E_IO
#undef RDCU_E_BUSY
#include "rdcuapi.h"

#define V86_END 0x10FFF0u       /* past FFFF:FFFF */
#define PACKET_MIN 13u

static unsigned int rd16(const unsigned char *p)
{
    return (unsigned int)p[0] | ((unsigned int)p[1] << 8);
}

static unsigned int rd32(const unsigned char *p)
{
    return rd16(p) | (rd16(p + 2) << 16);
}

unsigned int rdcu_fwd_linear(unsigned int farptr)
{
    return ((farptr >> 16) << 4) + (farptr & 0xFFFFu);
}

/* A span past its segment's end goes on in linear memory, as the DOS image
 * serves it. One the caller cannot address, or a read of the disk into the
 * driver's resident part, is refused.
 */
int rdcu_fwd_span(const RDCU_FWD_LIMITS *limits, unsigned int linear,
                  unsigned int bytes, unsigned int access)
{
    if (bytes > RDCU_FWD_PAYLOAD_MAX)
        return RDCU_E_BADARG;
    if (linear > V86_END || bytes > V86_END - linear)
        return RDCU_E_DENIED;
    if ((access & RDCU_FWD_OUT) && bytes &&
        linear < limits->resident_linear + limits->resident_bytes &&
        limits->resident_linear < linear + bytes)
        return RDCU_E_DENIED;
    return RDCU_E_OK;
}

static void add_field(RDCU_FWD_PLAN *plan, unsigned int offset, unsigned int bytes)
{
    RDCU_FWD_FIELD *field = &plan->field[plan->fields++];

    field->offset = offset;
    field->bytes = bytes;
}

static int data(const RDCU_FWD_LIMITS *limits, RDCU_FWD_PLAN *plan,
                unsigned int farptr, unsigned int bytes, unsigned int access)
{
    plan->linear = rdcu_fwd_linear(farptr);
    plan->bytes = bytes;
    plan->access = access;
    return rdcu_fwd_span(limits, plan->linear, bytes, access);
}

/* The generic IOCTLs of the block layer (dos_ioctl). The track read and
 * write have a buffer of their own behind the block and are not served here;
 * the query (command 19h) answers the same.
 */
static int ioctl(const RDCU_FWD_LIMITS *limits, const unsigned char *s, RDCU_FWD_PLAN *plan)
{
    unsigned int bytes, access = RDCU_FWD_IN | RDCU_FWD_OUT;

    if (s[0x0D] != 0x08 && s[0x0D] != 0x48)
        return RDCU_E_UNSUPPORTED;
    switch (s[0x0E]) {
    case 0x60:                  /* get device parameters: 7 bytes and the BPB */
        bytes = s[0x0D] == 0x48 ? 60u : 38u;
        break;
    case 0x66:                  /* get media ID */
        bytes = 25u;
        break;
    case 0x67:                  /* get access flag */
        bytes = 2u;
        break;
    case 0x42:                  /* format track, verify track: the special function byte */
    case 0x62:
        bytes = 1u;
        break;
    case 0x40:                  /* set device parameters, media ID, access flag: nothing read */
    case 0x46:
    case 0x47:
        bytes = 0;
        break;
    default:
        return RDCU_E_UNSUPPORTED;
    }
    if (s[2] == 0x19)
        return RDCU_E_OK;
    return data(limits, plan, rd32(s + 0x13), bytes, access);
}

/* packet: RDCU_FWD_PACKET bytes. Its first byte is the length DOS gives. */
int rdcu_fwd_plan(const RDCU_FWD_LIMITS *limits, const unsigned char *packet,
                  RDCU_FWD_PLAN *plan)
{
    unsigned int length = packet[0], command = packet[2];

    plan->linear = plan->bytes = plan->access = plan->fields = 0;
    add_field(plan, 3, 2);
    if (length < PACKET_MIN)
        return RDCU_E_BADARG;
    switch (command) {
    case 0x01:                  /* media check: the answer and the volume label's address */
        if (length < 0x0F)
            return RDCU_E_BADARG;
        add_field(plan, 0x0E, 1);
        if (length >= 0x13)
            add_field(plan, 0x0F, 4);
        return RDCU_E_OK;
    case 0x02:                  /* build BPB: its address in the resident control block */
        if (length < 0x16)
            return RDCU_E_BADARG;
        add_field(plan, 0x12, 4);
        return RDCU_E_OK;
    case 0x04:
    case 0x08:
    case 0x09:
        if (length < 0x16)
            return RDCU_E_BADARG;
        add_field(plan, 0x12, 2);
        if (length >= 0x1A)
            add_field(plan, 0x16, 4);
        return data(limits, plan, rd32(packet + 0x0E), rd16(packet + 0x12) * RDCU_FWD_SECTOR,
                    command == 0x04 ? RDCU_FWD_OUT : RDCU_FWD_IN);
    case 0x17:
        add_field(plan, 1, 1);
        return RDCU_E_OK;
    case 0x13:
        return length < 0x17 ? RDCU_E_BADARG : ioctl(limits, packet, plan);
    case 0x19:
        return length < 0x0F ? RDCU_E_BADARG : ioctl(limits, packet, plan);
    case 0x0D:
    case 0x0E:
    case 0x0F:
    case 0x18:
        return RDCU_E_OK;
    }
    return RDCU_E_UNSUPPORTED;
}

unsigned int rdcu_fwd_dos_status(int error)
{
    return error == RDCU_E_UNSUPPORTED ? 0x8103u : 0x810Cu;
}

/* As the MSCDEX half reads them (src/common/rdcucdx.c), which takes no packet's
 * own length for them, and an IOCTL's transfer count. A command not named here has no field past the header.
 */
unsigned int rdcu_fwd_cd_packet(unsigned int command)
{
    switch (command) {
    case RDCU_FWD_CD_IOCTL_IN:
    case RDCU_FWD_CD_IOCTL_OUT:
        return 20u;
    case RDCU_FWD_CD_READ:
        return 25u;
    case 131:                   /* seek */
        return 24u;
    case 132:                   /* play audio */
        return 22u;
    }
    return RDCU_CDREQ_MIN;
}

unsigned int rdcu_fwd_cd_block(unsigned int command, unsigned int code)
{
    static const unsigned char in[16] = { 1, 6, 1, 1, 9, 2, 5, 4, 5, 2, 7, 7, 11, 1, 11, 11 };

    if (command == RDCU_FWD_CD_IOCTL_OUT)
        return code == 1 ? 2u : 1u;     /* the door's lock has an argument */
    return code < sizeof(in) ? in[code] : 1u;
}
