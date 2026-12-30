/* Host model of the enhanced mode driver's camera part (src/vxd/rdcuvcam.c,
 * design record 0036): the camera code and the controller side are fakes; the
 * part's own decisions are checked. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rdcuvcam.c"

#define CHECK(cond) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #cond); \
        exit(1); \
    } \
} while (0)

RDHO_TABLES rdcu_offered;
static struct rdcu_cam_glue fake_glue;
static const struct rdcu_camh_ops *ops;
static int registers, refuse_register, services, stopping_services;
static unsigned stops, stopped_slot, heap_allocs, heap_frees, part_allocs, part_frees;
static int closes, refuse_alloc, call_allocates, stop_pending;
static unsigned short answer;
static char last_line[128];
static unsigned long blocks[8][2];      /* stand-ins, by address */
static void *seen;
static unsigned long alloc_size = 600000UL, run_bytes = 262144UL;

struct rdcu_cam_glue *rdcu_camh_register(const struct rdcu_camh_ops *o,
    const struct rdcu_cam_plan_scratch *scratch, ULONG pool_kb, ULONG pool_max_kb)
{
    CHECK(o && scratch && scratch->heap && scratch->pages && scratch->blocks);
    CHECK(pool_kb == pool_max_kb);
    ops = o;
    ++registers;
    return refuse_register ? NULL : &fake_glue;
}

void rdcu_camh_close(void) { ++closes; }

void rdcu_camh_service(int stopping)
{
    if (stopping) ++stopping_services;
    else ++services;
}

unsigned short rdcu_cam_call(struct rdcu_cam_glue *g, struct rdcu_apireq *r, UCHAR *buf)
{
    (void)buf;
    CHECK(g == &fake_glue);
    if (r->fn == RDCU_FN_CAM_STOP) { ++stops; stopped_slot = r->arg0; }
    if (call_allocates) {
        seen = rdcu_big_alloc(alloc_size);
        if (seen) rdcu_big_free(seen);
    }
    return answer;
}

unsigned rdcu_run_dma_runs(void *context, unsigned capacity,
                           void (*put)(void *, unsigned, u32, u32))
{
    CHECK(capacity);
    put(context, 0, 0x01000000UL, run_bytes);
    return 1;
}

int rdcv_on_work_stack(void) { return 1; }
int rdcu_stop_pending(void) { return stop_pending; }
void *RdcuSvcMemAlloc(RDCU_SIZE size) { ++heap_allocs; return size ? blocks[7] : NULL; }
void RdcuSvcMemFree(void *p) { CHECK(p != NULL); ++heap_frees; }

static void *core_alloc(unsigned long bytes)
{
    CHECK(bytes);
    if (refuse_alloc) return NULL;
    return blocks[part_allocs++ % 6];
}
static void core_free(void *p) { CHECK(p != NULL); ++part_frees; }
static unsigned long core_now(void) { return 1234; }
static void core_log(const char *line) { strncpy(last_line, line, sizeof(last_line) - 1); }

static const struct rdcu_vpart_core table = {
    sizeof(struct rdcu_vpart_core), RDCU_VPART_ABI, core_alloc, core_free,
    NULL, NULL, core_now, core_log
};

static void put(void *context, unsigned i, ULONG base, ULONG bytes)
{
    struct rdcu_cam_run *run = (struct rdcu_cam_run *)context + i;
    run->base = base;
    run->bytes = bytes;
}

static unsigned short call(const struct rdcu_vpart *p, unsigned short fn,
                           unsigned long arg0, unsigned long vm)
{
    struct rdcu_apireq r;
    struct rdcu_vcaller c;
    memset(&r, 0, sizeof(r));
    r.fn = fn;
    r.arg0 = arg0;
    c.vm = vm;
    return p->call(&r, NULL, &c);
}

int main(void)
{
    const struct rdcu_vpart *p;
    struct rdcu_vpart_core old = table;
    struct rdcu_cam_run runs[4];
    RDCU_HOST host;
    void *big;

    old.abi = RDCU_VPART_ABI + 1;
    CHECK(!rdcu_vcam_part(&old));
    p = rdcu_vcam_part(&table);
    CHECK(p && p->size == sizeof(*p) && p->abi == RDCU_VPART_ABI && p->id == RDCU_VPART_CAMERA);
    CHECK(p->fn_first == RDCU_FN_CAM_DEVS && p->fn_last == RDCU_FN_CAM_FRAME && p->call);

    /* Not chosen: nothing is registered. */
    rdcu_offered.settings.ownership = RDHO_SW_NOCAM;
    CHECK(p->start() && !registers);
    rdcu_offered.settings.ownership = 0;
    refuse_register = 1;
    CHECK(p->start() && registers == 1);
    refuse_register = 0;
    CHECK(!p->start() && registers == 2);

    /* A block of the class memory: the heap's below 64 KB and outside the
       part's entries, pages inside them, a refusal as none. */
    big = rdcu_big_alloc(600000UL);
    CHECK(big && heap_allocs == 1 && !part_allocs);
    rdcu_big_free(big);
    CHECK(heap_frees == 1);
    call_allocates = 1;
    answer = RDCU_E_OK;
    call(p, RDCU_FN_CAM_DEVS, 0, 1);
    CHECK(part_allocs == 1 && part_frees == 1 && heap_allocs == 1);
    refuse_alloc = 1;
    call(p, RDCU_FN_CAM_DEVS, 0, 1);
    CHECK(!seen && heap_allocs == 1 && part_allocs == 1);
    refuse_alloc = call_allocates = 0;

    /* A stream's buffers below 64 KB are pages too, so that they do not fill
       the heap; a few hundred bytes stay the heap's. */
    call_allocates = 1;
    alloc_size = 16384UL;
    call(p, RDCU_FN_CAM_DEVS, 0, 1);
    CHECK(part_allocs == 2 && part_frees == 2 && heap_allocs == 1);
    alloc_size = 192UL;
    call(p, RDCU_FN_CAM_DEVS, 0, 1);
    CHECK(part_allocs == 2 && heap_allocs == 2);
    alloc_size = 600000UL;
    call_allocates = 0;

    /* The machine that started a stream ends: its stream alone is stopped. */
    CHECK(call(p, RDCU_FN_CAM_START, 1, 0x80001000UL) == RDCU_E_OK);
    p->vm_gone(0x80002000UL);
    CHECK(!stops);
    p->vm_gone(0x80001000UL);
    CHECK(stops == 1 && stopped_slot == 1);
    p->vm_gone(0x80001000UL);
    CHECK(stops == 1);
    /* A stop refused is asked again at each pass until it is taken. */
    call(p, RDCU_FN_CAM_START, 1, 0x80003000UL);
    answer = RDCU_E_BUSY;
    p->vm_gone(0x80003000UL);
    CHECK(stops == 2);
    p->service(1);
    CHECK(stops == 3);
    answer = RDCU_E_OK;
    p->service(2);
    CHECK(stops == 4 && stopped_slot == 1);
    p->service(3);
    CHECK(stops == 4);
    services = 0;
    /* A start refused owns nothing; a stop by the program ends ownership. */
    answer = RDCU_E_SMALL;
    CHECK(call(p, RDCU_FN_CAM_START, 2, 0x80001000UL) == RDCU_E_SMALL);
    answer = RDCU_E_OK;
    call(p, RDCU_FN_CAM_START, 3, 0x80001000UL);
    call(p, RDCU_FN_CAM_STOP, 3, 0x80001000UL);
    stops = 0;
    p->vm_gone(0x80001000UL);
    CHECK(!stops);

    p->service(5);
    CHECK(services == 1 && !stopping_services);
    p->stop(1);
    CHECK(!closes);                     /* a fatal end touches no hardware */
    p->stop(0);
    CHECK(closes == 1 && !stopping_services);

    /* The host's side of the camera code. */
    CHECK(ops->clock() == 1234 && ops->on_work() && !ops->fenced());
    stop_pending = 1;
    CHECK(ops->fenced());
    CHECK(!ops->queue_ms());            /* the hand-over's value, as the cores got it */
    rdcu_offered.settings.entries[RDCU_SET_ISO_QUEUE_MS].value = 77;
    CHECK(ops->queue_ms() == 77);
    rdcu_offered.settings.entries[RDCU_SET_ISO_QUEUE_MS].value = 320;
    CHECK(ops->queue_ms() == 128);      /* as the cores were given it */
    CHECK(ops->queues && ops->queues->late_us == 10000UL && ops->queues->ms[0] == 120);
    CHECK(ops->queues->ms[1] && ops->queues->ms[1] < 120);
    CHECK(ops->queues->spare());
    run_bytes = 100000UL;               /* less than what must stay free */
    CHECK(!ops->queues->spare());
    run_bytes = 262144UL;
    memset(&host, 0, sizeof(host));
    rdcu_offered.pci[0].bdf = 0x38;
    rdcu_offered.pci[0].type = 2;
    host.bdf = 0x38;
    CHECK(ops->hc(&host) == RDCU_CAM_HC_EHCI);
    CHECK(ops->usbdev(&host, NULL) && ops->usbdev(&host, NULL) != ops->usbdev(&host, NULL));
    CHECK(ops->pool_entries() == VCAM_BLOCKS);
    CHECK(ops->pool_runs(1, runs, 4, put) == 1 && runs[0].bytes == 262144UL);
    CHECK(ops->pool_runs(0, runs, 4, put) == 1 && runs[0].bytes == VCAM_CLASS_BYTES);
    ops->log(RDCU_CAM_NOTICE_POOL, 0, 0);
    CHECK(strstr(last_line, "memory"));
    printf("Win386 camera part model passed\n");
    return 0;
}
