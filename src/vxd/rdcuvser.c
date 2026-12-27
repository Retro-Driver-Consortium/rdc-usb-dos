/* The serial ports of the Windows 3.x enhanced mode driver (design record 0016,
   section 15). The DOS driver's resident code goes on serving INT 14h and the
   interface's serial functions in every virtual machine, on its own ring area in
   conventional memory; this part runs the image's worker (rdcusrg.c) on that
   area and says so in the area's flags. The list of ports and their rates, which
   the image answers in DOS, are the two calls this part answers. */
#include "rdcuvsvc.h"
/* the core's codes of these two names; the interface's stand here */
#undef RDCU_E_IO
#undef RDCU_E_BUSY
#include "rdcuapi.h"
#include "rdcucpu.h"
#include "rdcusrg.h"
#include "rdcuvprt.h"
#include "rdcuclut.h"

/* The image's two answers, as rdcuapic.h has them: that header is the whole
   dispatcher's, which no unit of this driver takes (shellapi.py). */
unsigned short rdcu_ser_list(struct rdcu_apireq *r, void *buf);
unsigned short rdcu_ser_rate(struct rdcu_apireq *r);

#define SA_FLAGS 5              /* the area's flags byte (rdcui14.inc) */
#define SAF_WINSERVED 4         /* Windows serves the ports: the resident gate stays open */

static volatile u8 *flags;
static const struct rdcu_vpart_core *vxd;

/* What the image's worker takes from the DOS driver, here: the time and the log
   are the core's, and its passes come on the worker's own timer, so that the
   wake it sets is read by nothing. */
volatile u32 rdcu_work_wake;

u32 rdcu_ms(void)
{
    return vxd->now_ms();
}

void rdcu_logf(u32 level, const char *fmt, ...)
{
    char line[256];
    va_list ap;

    if (level > 2)              /* rdcuosn.h's LOG_INFO: the level without /D */
        return;
    va_start(ap, fmt);
    RdcuClUtFormatV(line, sizeof(line), fmt, ap);
    va_end(ap);
    vxd->log(line);
}

/* This driver's host structure (rdcuvsvc.h), not the DOS driver's. */
u32 rdcu_ser_bdf(const RDCU_HOST *host)
{
    return ((const struct RdcuHost *)host)->bdf;
}

/* The USB tree's number of a port's device: none is kept here. */
u16 rdcu_ser_tree_id(const RDCU_HOST *host, const RDCU_DEV *dev)
{
    (void)host;
    (void)dev;
    return 0xFFFF;
}

/* As rdcuapi.c asks the image in DOS; r and buf are the core's copies. */
static unsigned short vser_call(struct rdcu_apireq *r, void *buf, const struct rdcu_vcaller *c)
{
    (void)c;
    if (r->rsv || r->arg2)
        return RDCU_E_BADARG;
    if (r->fn == RDCU_FN_SER_RATE) {
        if (r->arg0 >= RDCU_SER_PORTS || r->buf || r->buflen)
            return RDCU_E_BADARG;
        return rdcu_ser_rate(r);
    }
    if (r->arg0 || r->arg1)
        return RDCU_E_BADARG;
    return rdcu_ser_list(r, r->buf ? buf : NULL);
}

static int vser_start(void)
{
    u32 linear = rdcu_vxd_ser_area(rdcu_ser_area_bytes());     /* 0: DOS serves no serial port */

    if (!linear || !rdcu_ser_area_fits(linear))
        return 1;
    rdcu_ser_area(linear);
    rdcu_ser_register();                /* the last step: it logs a refusal of its own */
    flags = (volatile u8 *)linear + SA_FLAGS;
    *flags |= SAF_WINSERVED;
    return 0;
}

static void vser_stop(int fatal)
{
    (void)fatal;
    if (flags)
        *flags &= (u8)~SAF_WINSERVED;
    flags = 0;
    rdcu_ser_disable();
}

static void vser_lost(void)
{
    rdcu_ser_lost();
    vser_stop(1);
}

static struct rdcu_vpart table = {
    sizeof(struct rdcu_vpart), RDCU_VPART_ABI, RDCU_VPART_SERIAL,
    RDCU_FN_SER_PORTS, RDCU_FN_SER_RATE, 0,
    vser_start, vser_call, 0, 0, vser_stop, vser_lost
};

const struct rdcu_vpart *rdcu_vser_part(const struct rdcu_vpart_core *core)
{
    vxd = core;
    return &table;
}
