/* partmodel.c - the base's side of the sound and camera parts of RDCUCORE.BIN
   (rdcusndbb.c, rdcucambb.c; design record 0055, section 6): with a part left
   out each entry answers "not there" and the part's table is not read; with
   it loaded each entry reaches the part. The loader reads the table through a
   pointer that is invalid where the part is out, as the image's page is.

   Written new in rdc-usb-dos; test code. */
#include <stdio.h>
#include "rdcusndbp.h"
#include "rdcucambp.h"

static int checks, failures;
#define CHECK(x) do { checks++; if (!(x)) { failures++; printf("FAIL %d: %s\n", __LINE__, #x); } } while (0)

extern const RDCUCL_CLASS *rdcu_snd_auclass, *rdcu_snd_mdclass;

static unsigned reached;
static int fk_open(int dev, u32 dir, u32 ring, u32 rate, u32 bits, u32 ch, u32 flt, u32 *id)
{ (void)dev; (void)dir; (void)ring; (void)rate; (void)bits; (void)ch; (void)flt; (void)id; reached++; return WINE_OK; }
static struct adev *fk_get(int i) { (void)i; reached++; return (struct adev *)&reached; }
static void fk_poll(void) { reached++; }
static unsigned short fk_call(struct rdcu_cam_glue *g, struct rdcu_apireq *r, UCHAR *buf)
{ (void)g; (void)r; (void)buf; reached++; return RDCU_E_OK; }
static void fk_gone(void) { reached++; }

static const RDCUCL_CLASS au, md;
static struct rdcu_sndp snd_part;
static struct rdcu_camp cam_part;
const struct rdcu_sndp * const rdcu_sndp_where = &snd_part;
const struct rdcu_camp * const rdcu_camp_where = &cam_part;

int main(void)
{
    u32 id = 0;
    unsigned char bytes[8] = { 1, 1, 1, 1, 1, 1, 1, 1 };

    snd_part.aeng_open = fk_open;
    snd_part.adev_get = fk_get;
    snd_part.aeng_poll = fk_poll;
    snd_part.auclass = &au;
    snd_part.mdclass = &md;
    cam_part.rdcu_cam_call = fk_call;
    cam_part.rdcu_camh_gone = fk_gone;

    /* both left out; the other part's bit and another switch change nothing */
    rdcu_sndp_load(RDCU_SW_SNDOUT | RDCU_SW_NOSND);
    rdcu_camp_load(RDCU_SW_CAMOUT | RDCU_SW_NOCAM);
    CHECK(aeng_open(0, 0, 0, 48000, 16, 2, 0, &id) == WINE_NODEV);
    CHECK(aeng_ctl(1, 0, 0) == WINE_BADFN);
    CHECK(aeng_mix(0, 0, 0, 0, &id) == WINE_NODEV);
    CHECK(aeng_dev_midi(0xFF, bytes, 1) == WINE_NODEV);
    CHECK(!adev_get(0));
    CHECK(!aeng_busy((struct adev *)0, 0));
    aeng_poll();
    aeng_shutdown();
    aeng_set(bytes, 0, 4);
    CHECK(bytes[0] == 0 && bytes[3] == 0 && bytes[4] == 1);
    CHECK(rdcu_snd_auclass && rdcu_snd_auclass != &au && !rdcu_snd_auclass->Attach);
    CHECK(rdcu_snd_mdclass && rdcu_snd_mdclass != &md && !rdcu_snd_mdclass->Attach);
    CHECK(rdcu_cam_call((struct rdcu_cam_glue *)0, (struct rdcu_apireq *)0, bytes) == RDCU_E_NODEV);
    CHECK(!rdcu_camh_register((const struct rdcu_camh_ops *)0, (const struct rdcu_cam_plan_scratch *)0, 1, 1));
    CHECK(!rdcu_api_camera);
    rdcu_camh_service(1);
    rdcu_camh_gone();
    CHECK(!reached);

    /* sound out, cameras in */
    rdcu_camp_load(RDCU_SW_SNDOUT);
    CHECK(aeng_open(0, 0, 0, 48000, 16, 2, 0, &id) == WINE_NODEV && !reached);
    CHECK(rdcu_cam_call((struct rdcu_cam_glue *)0, (struct rdcu_apireq *)0, bytes) == RDCU_E_OK && reached == 1);

    /* sound in too */
    rdcu_sndp_load(RDCU_SW_CAMOUT);
    reached = 0;
    CHECK(aeng_open(0, 0, 0, 48000, 16, 2, 0, &id) == WINE_OK);
    CHECK(adev_get(0) != 0);
    aeng_poll();
    rdcu_camh_gone();
    CHECK(reached == 4);
    CHECK(rdcu_snd_auclass == &au && rdcu_snd_mdclass == &md);

    printf("partmodel: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
