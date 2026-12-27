/* rdcusrbb.c - the base's side of the serial part (design record 0055,
   section 6): the table of entries with its stubs, the functions the base
   calls, each through the table, and the table's loading. A stub does what
   the part does where /NOSER turns it off: no port, nothing kept.

   Written new in rdc-usb-dos; not from WINUSB. */
#include "rdcusrbp.h"

static void stub_area(u32 lin)
{
    (void)lin;
}

static void stub_request(u32 lin)
{
    (void)lin;
}

static void stub_disable(void)
{
}

static void stub_register(void)
{
}

static int stub_take(int failed)
{
    (void)failed;
    return 0;
}

static void stub_lost_host(struct RdcuHost *host)
{
    (void)host;
}

#if RDCU_API_V09
static unsigned short stub_list(struct rdcu_apireq *r, void *buf)
{
    (void)r;
    (void)buf;
    return RDCU_E_OK;
}

static unsigned short stub_rate(struct rdcu_apireq *r)
{
    (void)r;
    return RDCU_E_NODEV;
}

static void stub_poll(volatile u32 *poll)
{
    (void)poll;
}

static int stub_serving(void)
{
    return 0;
}

static void stub_stopping(struct RdcuHost *host, int gone)
{
    (void)host;
    (void)gone;
}

static void stub_present(struct RdcuHost *host, struct RdcuDev *dev, int complete)
{
    (void)host;
    (void)dev;
    (void)complete;
}

static void stub_restarted(struct RdcuHost *host, int usable)
{
    (void)host;
    (void)usable;
}

static void stub_discovery(unsigned window_ms)
{
    (void)window_ms;
}

#endif

static struct rdcu_srp srp = {
    stub_area,
    stub_request,
    stub_disable,
    stub_register,
    stub_take,
    stub_lost_host,
#if RDCU_API_V09
    stub_list,
    stub_rate,
    stub_poll,
    stub_serving,
    stub_stopping,
    stub_present,
    stub_restarted,
    stub_discovery,
#endif
};

/* the part boundary object's word: the address of the part's own table */
extern const struct rdcu_srp * const rdcu_srp_where;

void rdcu_srp_load(unsigned own)
{
    if (!(own & RDCU_SW_SEROUT))
        srp = *rdcu_srp_where;      /* a part left out is not read: its pages are not present */
}

void rdcu_ser_area(u32 lin)
{
    srp.ser_area(lin);
}

void rdcu_ser_request(u32 lin)
{
    srp.ser_request(lin);
}

void rdcu_ser_disable(void)
{
    srp.ser_disable();
}

void rdcu_ser_register(void)
{
    srp.ser_register();
}

int rdcu_ser_take(int failed)
{
    return srp.ser_take(failed);
}

void rdcu_ser_lost_host(struct RdcuHost *host)
{
    srp.ser_lost_host(host);
}

#if RDCU_API_V09
unsigned short rdcu_ser_list(struct rdcu_apireq *r, void *buf)
{
    return srp.ser_list(r, buf);
}

unsigned short rdcu_ser_rate(struct rdcu_apireq *r)
{
    return srp.ser_rate(r);
}

void rdcu_ser_poll(volatile u32 *poll)
{
    srp.ser_poll(poll);
}

int rdcu_ser_serving(void)
{
    return srp.ser_serving();
}

void rdcu_ser_stopping(struct RdcuHost *host, int gone)
{
    srp.ser_stopping(host, gone);
}

void rdcu_ser_present(struct RdcuHost *host, struct RdcuDev *dev, int complete)
{
    srp.ser_present(host, dev, complete);
}

void rdcu_ser_restarted(struct RdcuHost *host, int usable)
{
    srp.ser_restarted(host, usable);
}

void rdcu_ser_discovery(unsigned window_ms)
{
    srp.ser_discovery(window_ms);
}
#endif
