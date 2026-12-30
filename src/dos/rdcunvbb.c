/* rdcunvbb.c - the base's side of the NVMe part (design record 0055, section
   6): the table of entries with its stubs, the functions the base calls, each
   through the table, and the table's loading. A stub does what the part does
   where it serves no NVMe drive: nothing started, nothing to stop, nothing
   offered or marked.

   Written new in rdc-usb-dos; not from WINUSB. */
#include "rdcunvbp.h"

static void stub_nv_init(int off)
{
    (void)off;
}

static void stub_nv_run(void)
{
}

static void stub_nv_serve(void)
{
}

static int stub_nv_starting(void)
{
    return 0;
}

static void stub_nv_down(int how)
{
    (void)how;
}

static void stub_nv_rollback(void)
{
}

static int stub_nv_down_done(void)
{
    return 1;
}

static int stub_nv_out(void)
{
    return 1;
}

static void stub_nv_close(void)
{
}

static void stub_nv_up(void)
{
}

static void stub_nv_taken_back(void)
{
}

static void stub_nv_fence_now(void)
{
}

static int stub_nv_shutdown(void)
{
    return 0;
}

static void stub_nv_figures(void)
{
}

static int stub_nv_offered(unsigned i, struct rdcu_nv_offered *out)
{
    (void)i;
    (void)out;
    return 0;
}

static unsigned long stub_nvb_unsafe_gone(void)
{
    return 0;
}

static struct rdcu_nvp nvp = {
    stub_nv_init,
    stub_nv_run,
    stub_nv_serve,
    stub_nv_starting,
    stub_nv_down,
    stub_nv_rollback,
    stub_nv_down_done,
    stub_nv_out,
    stub_nv_close,
    stub_nv_up,
    stub_nv_taken_back,
    stub_nv_fence_now,
    stub_nv_shutdown,
    stub_nv_figures,
    stub_nv_offered,
    stub_nvb_unsafe_gone,
};

/* the part boundary object's word: the address of the part's own table */
extern const struct rdcu_nvp * const rdcu_nvp_where;

void rdcu_nvp_load(unsigned long own)
{
    if (!(own & RDCU_SW_NVOUT))
        nvp = *rdcu_nvp_where;      /* a part left out is not read: its pages are not present */
}

void rdcu_nv_init(int off)
{
    nvp.nv_init(off);
}

void rdcu_nv_run(void)
{
    nvp.nv_run();
}

void rdcu_nv_serve(void)
{
    nvp.nv_serve();
}

int rdcu_nv_starting(void)
{
    return nvp.nv_starting();
}

void rdcu_nv_down(int how)
{
    nvp.nv_down(how);
}

void rdcu_nv_rollback(void)
{
    nvp.nv_rollback();
}

int rdcu_nv_down_done(void)
{
    return nvp.nv_down_done();
}

int rdcu_nv_out(void)
{
    return nvp.nv_out();
}

void rdcu_nv_close(void)
{
    nvp.nv_close();
}

void rdcu_nv_up(void)
{
    nvp.nv_up();
}

void rdcu_nv_taken_back(void)
{
    nvp.nv_taken_back();
}

void rdcu_nv_fence_now(void)
{
    nvp.nv_fence_now();
}

int rdcu_nv_shutdown(void)
{
    return nvp.nv_shutdown();
}

void rdcu_nv_figures(void)
{
    nvp.nv_figures();
}

int rdcu_nv_offered(unsigned i, struct rdcu_nv_offered *out)
{
    return nvp.nv_offered(i, out);
}

unsigned long rdcu_nvb_unsafe_gone(void)
{
    return nvp.nvb_unsafe_gone();
}
