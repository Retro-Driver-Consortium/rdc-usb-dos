/* rdcutbb.c - the base's side of the Thunderbolt and USB4 part (design
   record 0055, section 6.3): the table of entries with its stubs, the
   functions the base calls, each through the table, and the table's loading.
   A stub answers "not there": no device, not this part's handle, an error,
   or nothing.

   Written new in rdc-usb-dos; not from WINUSB. */
#include "rdcutbp.h"

/* RDCU_SW_TBOUT (rdcutest.h): the shell left the part out of memory */
#define TBP_OUT     0x0400u

static void stub_tb_boot(void)
{
}

static void stub_tb_scan(const unsigned long *locs, unsigned n, unsigned long missed)
{
    (void)locs;
    (void)n;
    (void)missed;
}

static int stub_tb_starting(void)
{
    return 0;
}

static void stub_tb_run(void)
{
}

static void stub_tb_up(void)
{
}

static void stub_tb_down(int how)
{
    (void)how;
}

static int stub_tb_down_done(void)
{
    return 1;
}

static int stub_tb_shutdown(void)
{
    return 0;
}

static unsigned stub_tb_view(void *out, unsigned max)
{
    (void)out;
    (void)max;
    return 0;
}

static void stub_tbo_apply(unsigned opts2)
{
    (void)opts2;
}

static int stub_hp_wanted(void)
{
    return 0;
}

static int stub_hp_settling(void)
{
    return 0;
}

static int stub_tsv_is(const RDCU_HOST *h)
{
    (void)h;
    return 0;
}

static void * stub_tsv_svc_dma_alloc(RDCU_HOST *host, RDCU_SIZE size, RDCU_SIZE align, RDCU_SIZE boundary, RDCU_DEVADDR *devaddr)
{
    (void)host;
    (void)size;
    (void)align;
    (void)boundary;
    (void)devaddr;
    return RDCU_NULL;
}

static void stub_tsv_svc_dma_free(RDCU_HOST *host, void *p, RDCU_SIZE size)
{
    (void)host;
    (void)p;
    (void)size;
}

static void stub_tsv_svc_dma_keep(RDCU_HOST *host)
{
    (void)host;
}

static RDCU_STATUS stub_tsv_svc_pci_read(RDCU_HOST *host, RDCU_U32 offset, void *buffer, RDCU_U32 length, RDCU_U32 *moved)
{
    (void)host;
    (void)offset;
    (void)buffer;
    (void)length;
    (void)moved;
    return RDCU_E_PARAM;
}

static RDCU_STATUS stub_tsv_svc_pci_write(RDCU_HOST *host, RDCU_U32 offset, const void *buffer, RDCU_U32 length, RDCU_U32 *moved)
{
    (void)host;
    (void)offset;
    (void)buffer;
    (void)length;
    (void)moved;
    return RDCU_E_PARAM;
}

static RDCU_STATUS stub_tsv_svc_pci_read_at(RDCU_HOST *host, RDCU_U32 bus, RDCU_U32 device, RDCU_U32 function, RDCU_U32 offset, void *buffer, RDCU_U32 length, RDCU_U32 *moved)
{
    (void)host;
    (void)bus;
    (void)device;
    (void)function;
    (void)offset;
    (void)buffer;
    (void)length;
    (void)moved;
    return RDCU_E_PARAM;
}

static RDCU_STATUS stub_tsv_svc_pci_write_at(RDCU_HOST *host, RDCU_U32 bus, RDCU_U32 device, RDCU_U32 function, RDCU_U32 offset, const void *buffer, RDCU_U32 length, RDCU_U32 *moved)
{
    (void)host;
    (void)bus;
    (void)device;
    (void)function;
    (void)offset;
    (void)buffer;
    (void)length;
    (void)moved;
    return RDCU_E_PARAM;
}

static RDCU_U32 stub_tsv_svc_sleep(RDCU_HOST *host, RDCU_U32 ms)
{
    (void)host;
    (void)ms;
    return RDCU_WAIT_CANCELLED;
}

static RDCU_U32 stub_tsv_svc_wait_cancelled(RDCU_HOST *host)
{
    (void)host;
    return 1;
}

static void stub_tsv_svc_wait_cancel(RDCU_HOST *host, RDCU_U32 reason)
{
    (void)host;
    (void)reason;
}

static void stub_tsv_svc_wake_work(RDCU_HOST *host)
{
    (void)host;
}

static unsigned long stub_tb_host_loc(unsigned i)
{
    (void)i;
    return 0xFFFFFFFFUL;
}

static int stub_tb_up_done(void)
{
    return 1;
}

static void stub_hp_nv(const struct rdcu_nv_side *side)
{
    (void)side;
}

static struct rdcu_tbp tbp = {
    stub_tb_boot,
    stub_tb_scan,
    stub_tb_starting,
    stub_tb_run,
    stub_tb_up,
    stub_tb_down,
    stub_tb_down_done,
    stub_tb_shutdown,
    stub_tb_view,
    stub_tbo_apply,
    stub_hp_wanted,
    stub_hp_settling,
    stub_tsv_is,
    stub_tsv_svc_dma_alloc,
    stub_tsv_svc_dma_free,
    stub_tsv_svc_dma_keep,
    stub_tsv_svc_pci_read,
    stub_tsv_svc_pci_write,
    stub_tsv_svc_pci_read_at,
    stub_tsv_svc_pci_write_at,
    stub_tsv_svc_sleep,
    stub_tsv_svc_wait_cancelled,
    stub_tsv_svc_wait_cancel,
    stub_tsv_svc_wake_work,
    stub_tb_host_loc,
    stub_tb_up_done,
    stub_hp_nv
};

/* the part boundary object's word: the address of the part's own table */
extern const struct rdcu_tbp * const rdcu_tbp_where;

void rdcu_tbp_load(unsigned own)
{
    if (!(own & TBP_OUT))
        tbp = *rdcu_tbp_where;      /* a part left out is not read: its pages are not present */
}

void rdcu_tb_boot(void)
{
    tbp.tb_boot();
}

void rdcu_tb_scan(const unsigned long *locs, unsigned n, unsigned long missed)
{
    tbp.tb_scan(locs, n, missed);
}

int rdcu_tb_starting(void)
{
    return tbp.tb_starting();
}

void rdcu_tb_run(void)
{
    tbp.tb_run();
}

void rdcu_tb_up(void)
{
    tbp.tb_up();
}

void rdcu_tb_down(int how)
{
    tbp.tb_down(how);
}

int rdcu_tb_down_done(void)
{
    return tbp.tb_down_done();
}

int rdcu_tb_shutdown(void)
{
    return tbp.tb_shutdown();
}

unsigned rdcu_tb_view(void *out, unsigned max)
{
    return tbp.tb_view(out, max);
}

void rdcu_tbo_apply(unsigned opts2)
{
    tbp.tbo_apply(opts2);
}

int rdcu_hp_wanted(void)
{
    return tbp.hp_wanted();
}

int rdcu_hp_settling(void)
{
    return tbp.hp_settling();
}

int rdcu_tsv_is(const RDCU_HOST *h)
{
    return tbp.tsv_is(h);
}

void * rdcu_tsv_svc_dma_alloc(RDCU_HOST *host, RDCU_SIZE size, RDCU_SIZE align, RDCU_SIZE boundary, RDCU_DEVADDR *devaddr)
{
    return tbp.tsv_svc_dma_alloc(host, size, align, boundary, devaddr);
}

void rdcu_tsv_svc_dma_free(RDCU_HOST *host, void *p, RDCU_SIZE size)
{
    tbp.tsv_svc_dma_free(host, p, size);
}

void rdcu_tsv_svc_dma_keep(RDCU_HOST *host)
{
    tbp.tsv_svc_dma_keep(host);
}

RDCU_STATUS rdcu_tsv_svc_pci_read(RDCU_HOST *host, RDCU_U32 offset, void *buffer, RDCU_U32 length, RDCU_U32 *moved)
{
    return tbp.tsv_svc_pci_read(host, offset, buffer, length, moved);
}

RDCU_STATUS rdcu_tsv_svc_pci_write(RDCU_HOST *host, RDCU_U32 offset, const void *buffer, RDCU_U32 length, RDCU_U32 *moved)
{
    return tbp.tsv_svc_pci_write(host, offset, buffer, length, moved);
}

RDCU_STATUS rdcu_tsv_svc_pci_read_at(RDCU_HOST *host, RDCU_U32 bus, RDCU_U32 device, RDCU_U32 function, RDCU_U32 offset, void *buffer, RDCU_U32 length, RDCU_U32 *moved)
{
    return tbp.tsv_svc_pci_read_at(host, bus, device, function, offset, buffer, length, moved);
}

RDCU_STATUS rdcu_tsv_svc_pci_write_at(RDCU_HOST *host, RDCU_U32 bus, RDCU_U32 device, RDCU_U32 function, RDCU_U32 offset, const void *buffer, RDCU_U32 length, RDCU_U32 *moved)
{
    return tbp.tsv_svc_pci_write_at(host, bus, device, function, offset, buffer, length, moved);
}

RDCU_U32 rdcu_tsv_svc_sleep(RDCU_HOST *host, RDCU_U32 ms)
{
    return tbp.tsv_svc_sleep(host, ms);
}

RDCU_U32 rdcu_tsv_svc_wait_cancelled(RDCU_HOST *host)
{
    return tbp.tsv_svc_wait_cancelled(host);
}

void rdcu_tsv_svc_wait_cancel(RDCU_HOST *host, RDCU_U32 reason)
{
    tbp.tsv_svc_wait_cancel(host, reason);
}

void rdcu_tsv_svc_wake_work(RDCU_HOST *host)
{
    tbp.tsv_svc_wake_work(host);
}

unsigned long rdcu_tb_host_loc(unsigned i)
{
    return tbp.tb_host_loc(i);
}

int rdcu_tb_up_done(void)
{
    return tbp.tb_up_done();
}

void rdcu_hp_nv(const struct rdcu_nv_side *side)
{
    tbp.hp_nv(side);
}
