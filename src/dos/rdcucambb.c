/* rdcucambb.c - the base's side of the camera part (design record 0055,
   section 6): the table of entries with its stubs, the functions the base
   calls, each through the table, and the table's loading. A stub answers as the part does with no camera:
   no glue, not there.

   Written new in rdc-usb-dos; not from WINUSB. */
#include "rdcucambp.h"

/* the interface's glue, none with the part out (rdcucamg.h) */
struct rdcu_cam_glue *rdcu_api_camera;

static unsigned short stub_rdcu_cam_call(struct rdcu_cam_glue *g, struct rdcu_apireq *r, UCHAR *buf)
{
    (void)g;
    (void)r;
    (void)buf;
    return RDCU_E_NODEV;
}

static void stub_rdcu_camh_gone(void)
{
}

static struct rdcu_cam_glue * stub_rdcu_camh_register(const struct rdcu_camh_ops *ops, const struct rdcu_cam_plan_scratch *scratch, ULONG pool_kb, ULONG pool_max_kb)
{
    (void)ops;
    (void)scratch;
    (void)pool_kb;
    (void)pool_max_kb;
    return 0;
}

static void stub_rdcu_camh_service(int stopping)
{
    (void)stopping;
}

static struct rdcu_camp camp = {
    stub_rdcu_cam_call,
    stub_rdcu_camh_gone,
    stub_rdcu_camh_register,
    stub_rdcu_camh_service,
};

/* the part boundary object's word: the address of the part's own table */
extern const struct rdcu_camp * const rdcu_camp_where;

void rdcu_camp_load(unsigned own)
{
    if (!(own & RDCU_SW_CAMOUT)) {
        camp = *rdcu_camp_where;      /* a part left out is not read: its pages are not present */
    }
}

unsigned short rdcu_cam_call(struct rdcu_cam_glue *g, struct rdcu_apireq *r, UCHAR *buf)
{
    return camp.rdcu_cam_call(g, r, buf);
}

void rdcu_camh_gone(void)
{
    camp.rdcu_camh_gone();
}

struct rdcu_cam_glue * rdcu_camh_register(const struct rdcu_camh_ops *ops, const struct rdcu_cam_plan_scratch *scratch, ULONG pool_kb, ULONG pool_max_kb)
{
    return camp.rdcu_camh_register(ops, scratch, pool_kb, pool_max_kb);
}

void rdcu_camh_service(int stopping)
{
    camp.rdcu_camh_service(stopping);
}
