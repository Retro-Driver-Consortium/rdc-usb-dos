/* rdcuapid.c - the DOS host's side of the programming interface's call (design
   record 0007, sections 3.3, 11 and 12; design record 0011, section 15, step 2;
   design record 0012, sections 5 to 7).

   Written new in rdc-usb-dos; not from WINUSB. The shell (rdcuapi.inc) copies the
   caller's request block into its slot, puts the slot's linear address in its
   request block api_req and runs the timer entry back to back with RDCU_TA_API
   until the block is done, as it runs a device request (rdcures.inc,
   rdcu_req_run). Here the timer entry takes the request and wakes the worker,
   which answers it by the body's dispatch (src/common/rdcuapi.c) between its
   passes, as it serves the device requests; where no worker runs (USB not
   started, no controller started) the timer entry answers it itself.

   After each pass the worker also keeps a copy of RDCU_FN_INFO's answer in the
   shell (api_kept), from which the shell answers RDCU_FN_INFO while the gate is
   closed (Windows has the controllers) or the driver stands aside, so that a tool
   can say why; its state byte is then the shell's, its time and counts those of
   the last pass before the gate closed.

   What the body's functions of the DOS tool read (record 0007, section 12),
   each given to rdcuapi.c, which holds their bounds: the tree, the descriptors
   and the controllers from this host's tables (rdcuhcc.c) and RdcuDevInfo, a
   device's id its place in the host's table plus 1; what a device's functions
   are, from rdc-usb-function-drivers' glues (HidFunction, MscBound); the input
   devices and the mouse block's words; the block layer's disks, units and
   BIOS disks with the DOS drives DOS mounted from each; a disk's sectors read
   through the bounce buffer; the stop of a storage device (rdcuej.c) and its
   mark; the log's level this host's, the class side's and the block layer's
   at once and the core's from its next start; the log kept from plat_putc in
   rdc-usb-core's text ring (rdculgx.c), and its export; the Thunderbolt view
   from rdcutb.c (record 0002, sections 4.47, 4.47.3 and 4.47.4). Since section 4.47.5 on rdc-usb-core's host contract
   alone: the form on its interim seam (UsbHcs, UsbDevs) went with the seam. */
#include <stddef.h>
#include "../include/rdcuho.h"
#include "../installer/rdcuver.h"
typedef char rdho_offer_size_must_match_layout[(sizeof(RDHO_BLOCK) == RDHO_SIZE &&
                                                sizeof(RDHO_TABLES) == RDHO_TABLES_SIZE) ? 1 : -1];
#include "rdcucpu.h"
#include "rdcuini2.h"
#include "rdcutest.h"
#include "rdcuhcc.h"
#include "rdcuirq.h"
#include "rdcublk.h"
#include "rdcuhdsg.h"
#include "rdculho.h"
#include "rdcumssc.h"
#include "rdcumssg.h"
#include "rdcuplac.h"
#include "rdcuosn.h"
#include "rdcuspd.h"
/* rdcuhost.h's RDCU_E_IO and RDCU_E_BUSY are the core's status codes;
   rdcuapi.h's are the interface's own answer codes (question 901). This
   file's contract form uses neither, so the core's are undef'd and the
   interface's follow. */
#undef RDCU_E_IO
#undef RDCU_E_BUSY
#include "rdcuapic.h"
#include "rdcuxfer.h"
#include "rdcuini.h"
#include "rdcucdx.h"
#include "rdcucdl.h"
#include "rdcuplt.h"
#include "rdcupins.h"                    /* written by the build: the commits the image is built from */
#include "rdculgx.h"
#ifdef RDCU_CAM_GLUE
#include "rdcucamh.h"
#include "rdcuclcb.h"
#include "rdcucmsg.h"
#endif

typedef char rdho_type_opts_[RDHO_OPT_NOUHCI == OPT_NOUHCI &&
                             (RDHO_OPT_NOUHCI >> 1) == OPT_NOOHCI &&
                             (RDHO_OPT_NOUHCI >> 2) == OPT_NOEHCI &&
                             (RDHO_OPT_NOUHCI >> 3) == OPT_NOXHCI &&
                             RDHO_OPT_NOHID == OPT_NOHID && RDHO_OPT_NOMSC == OPT_NOMSC &&
                             RDHO_OPT_NOROUTE == OPT_NOROUTE ? 1 : -1];

/* ---- the shell's block, the log, the status, the disks and the options ---- */

static u32 pci_last;                    /* FFFFFFFFh: no PCI configuration mechanism #1 */

/* RDCU_HCW_ is RDCU_HW_ as rdcuos.c gives it. */
typedef char rdcu_hcw_[RDCU_HCW_NOHC == RDCU_HW_NOHC && RDCU_HCW_NOTHC == RDCU_HW_NOTHC &&
                       RDCU_HCW_BADSW == RDCU_HW_BADSW &&
                       RDCU_HCW_NOMSC == RDCU_HW_NOMSC && RDCU_HCW_TYPESW == RDCU_HW_TYPESW &&
                       RDCU_HCW_BOOTDISK == RDCU_HW_BOOTDISK &&
                       RDCU_HCW_TAKEN == RDCU_HW_TAKEN ? 1 : -1];

static u32 hc_cfg(u32 bdf, u32 off, int size)
{
    u32 v = rdcu_pci_found(bdf, off) >> ((off & 3) * 8);
    return size == 1 ? v & 0xFF : size == 2 ? v & 0xFFFF : v;
}

/* the shell's block, the log kept, the build's identity and the status */

/* the shell's block (rdcuapi.inc, api_req and api_kept): the same layout */
struct rdcu_apish {
    struct rdcu_req req;                /* state, and the linear address of the shell's copy of the request block */
    unsigned char kept[RDCU_INFO_BYTES];
    unsigned char slot[RDCU_REQ_BYTES];
    u32 caller;                         /* original ES:BX */
    u32 shell_lo, shell_hi, lol, aud_umb, aud_ems;
    u32 wcb_lin;                        /* the sound bridge's block (rdcuwcb.inc) */
    u8 wcb_st;                          /* 0 none, 1 answering, 2 withdrawn, 3 not given */
    u32 xms_lo, xms_hi;                  /* INIT's locked XMS allocation, exclusive end */
    u16 stage_seg;
};

/* Match rdcucall.inc's assembly-time offset checks. */
typedef char apish_req_offset[offsetof(struct rdcu_apish, req) == 0 ? 1 : -1];
typedef char apish_kept_offset[offsetof(struct rdcu_apish, kept) == 8 ? 1 : -1];
typedef char apish_slot_offset[offsetof(struct rdcu_apish, slot) ==
                              8 + RDCU_INFO_BYTES ? 1 : -1];
typedef char apish_caller_offset[offsetof(struct rdcu_apish, caller) ==
                                8 + RDCU_INFO_BYTES + RDCU_REQ_BYTES ? 1 : -1];
typedef char apish_lo_offset[offsetof(struct rdcu_apish, shell_lo) ==
                            12 + RDCU_INFO_BYTES + RDCU_REQ_BYTES ? 1 : -1];
typedef char apish_hi_offset[offsetof(struct rdcu_apish, shell_hi) ==
                            16 + RDCU_INFO_BYTES + RDCU_REQ_BYTES ? 1 : -1];

typedef char apish_umb_offset[offsetof(struct rdcu_apish, aud_umb) ==
                             24 + RDCU_INFO_BYTES + RDCU_REQ_BYTES ? 1 : -1];
typedef char apish_ems_offset[offsetof(struct rdcu_apish, aud_ems) ==
                             28 + RDCU_INFO_BYTES + RDCU_REQ_BYTES ? 1 : -1];
typedef char apish_wcb_offset[offsetof(struct rdcu_apish, wcb_lin) ==
                             32 + RDCU_INFO_BYTES + RDCU_REQ_BYTES ? 1 : -1];
typedef char apish_wcb_state_offset[offsetof(struct rdcu_apish, wcb_st) ==
                                   36 + RDCU_INFO_BYTES + RDCU_REQ_BYTES ? 1 : -1];
typedef char apish_xms_lo_offset[offsetof(struct rdcu_apish, xms_lo) ==
                                40 + RDCU_INFO_BYTES + RDCU_REQ_BYTES ? 1 : -1];
typedef char apish_xms_hi_offset[offsetof(struct rdcu_apish, xms_hi) ==
                                44 + RDCU_INFO_BYTES + RDCU_REQ_BYTES ? 1 : -1];

#if RDCU_API_V09
typedef char apish_stage_offset[offsetof(struct rdcu_apish, stage_seg) ==
    48 + RDCU_INFO_BYTES + RDCU_REQ_BYTES ? 1 : -1];
#endif
static struct rdcu_apish *sh;

#if RDCU_API_V09 || defined(RDCU_CAM_GLUE)
static u16 dev_tree_id(const RDCU_HOST *host, const RDCU_DEV *dev)
{
    unsigned i;

    for (i = 0; i < RDCU_HCC_DEVS; i++)
        if (rdcu_hcc_devs[i].dev == dev && rdcu_hcc_devs[i].host == host)
            return (u16)(i + 1);
    return 0;
}
#endif

#ifdef RDCU_CAM_GLUE
/* The class binding and the glue's upward calls are rdcucamh.c's; what follows
   is this host's. */
/* Free runs are apart, so the largest pool's 989 pages have at most half as
   many. Past the heap's the listing counts less than there is. */
#define CAM_HEAP_RUNS 128
#define CAM_PAGE_RUNS ((RDCU_CAM_POOL_MAX / 4 * 3 / 5 + 1) / 2)

typedef char cam_heap_keep_same[RDCU_CAM_HEAP_KEEP == RDCU_BIG_KEEP &&
                                RDCU_CAM_PAGES_KEEP == RDCU_BIG_PAGES_KEEP ? 1 : -1];
static struct rdcu_cam_run cam_heap[CAM_HEAP_RUNS], cam_pages[CAM_PAGE_RUNS];
static struct rdcu_cam_block cam_blocks[RDCU_CAM_XFER_MAX + RDCU_CAM_BLOCKS];
static const struct rdcu_cam_plan_scratch cam_scratch = {
    cam_heap, cam_pages, CAM_HEAP_RUNS, CAM_PAGE_RUNS, cam_blocks
};

/* The isochronous queue the cores were started with. */
static ULONG cam_queue_ms(void)
{
    const struct rdcu_ini_row *queue = rdcu_ini_contract(RDCU_SET_ISO_QUEUE_MS);
    return queue ? queue->value : RDCU_INI_ISOQUEUEMS_DEFAULT;
}

static int cam_fenced(void)
{
    return rdcu_hcc_fenced != 0;
}

static int cam_hc(RDCU_HOST *host)
{
    return host->type == HCC_UHCI ? RDCU_CAM_HC_UHCI :
           host->type == HCC_OHCI ? RDCU_CAM_HC_OHCI :
           host->type == HCC_EHCI ? RDCU_CAM_HC_EHCI : RDCU_CAM_HC_XHCI;
}

static void cam_log(int reason, ULONG value, ULONG granted_ms)
{
    if (reason == RDCU_CAM_NOTICE_GRANT) rdcu_logf(0, RDCU_CAM_LOG_TIME, value, granted_ms);
    else if (reason == RDCU_CAM_NOTICE_TIME) rdcu_log(RDCU_CAM_LOG_TIMING);
    else if (reason == RDCU_CAM_NOTICE_IDLE) rdcu_log(RDCU_CAM_LOG_IDLE);
    else if (!value) rdcu_log(RDCU_CAM_LOG_POOL_MOST);
    else rdcu_logf(0, RDCU_CAM_LOG_POOL, value);
}

/* A camera of a part the user left out (design record 0055) is declined with a line that
   says why. */
static USHORT cam_usbdev(const RDCU_HOST *host, const RDCU_DEV *dev)
{
    if (rdcu_own & RDCU_SW_NOCAM) {
        rdcu_log("dos: camera: device not used: cameras are left out (RdcUsbDosNoCamera)\n");
        return 0;
    }
    return dev_tree_id(host, dev);
}

/* With the cameras left out their part is not in memory: this row of the base alone says so
   for a camera plugged in, and takes none. */
static RDCUCL_STATUS cam_left(RDCU_HOST *host, RDCU_DEV *dev, const UCHAR *iface, const UCHAR *end)
{
    (void)iface;
    (void)end;
    (void)cam_usbdev(host, dev);
    return RDCUCL_CB_DECLINED;
}

static const RDCUCL_CB_ROW cam_left_row = {
    "camera", 0x0E, 1, cam_left, NULL, NULL, NULL, NULL, TRUE
};

static const struct rdcu_camh_ops cam_host = {
    rdcu_ms, rdcu_on_work_stack, cam_fenced, cam_queue_ms, cam_usbdev, cam_hc,
    rdcu_pool_runs, rdcu_pool_entries, cam_log
};

void rdcu_api_cam_register(void)
{
    struct rdcu_cam_glue *glue;

    if (rdcu_mode != RDCU_MODE_DOS) return;
    if (rdcu_own & RDCU_SW_NOCAM) {
        (void)RdcuClCbRegister(&cam_left_row);
        return;
    }
    glue = rdcu_camh_register(&cam_host, &cam_scratch,
                              rdcu_os.heap_size / 1024 + rdcu_os.dma_pages * 4,
                              RDCU_CAM_POOL_MAX);
    if (glue) rdcu_api_camera = glue;
}

void rdcu_api_cam_gone(void)
{
    rdcu_camh_gone();
}

void rdcu_api_cam_service(int stopping)
{
    if (rdcu_api_camera) rdcu_camh_service(stopping);
    else if (stopping) rdcu_camh_gone();
}
#endif

static u32 start_ms;
static RDHO_TABLES ho_tables;           /* the offer's rows, and the devices stopped (below) */
void rdcu_stop_rows_use(RDHO_STOP *rows);
int rdcu_stopped_dev(u32 dev);
static u32 calls, cdreqs, direct;
static u32 ejected[RDCU_HCC_DEVS];      /* a device stopped by RDCU_FN_USBEJECT: its place's generation (rdcuhcc.h) */

/* the log kept for RDCU_FN_LOG and RDCU_FN_LOGX: every line plat_putc
   sends, in rdc-usb-core's text ring, whose memory is the image's
   (rdculgx.c; design record 0007, section 16) */
static const u8 core_commit[20] = { RDCU_CORE_COMMIT };
static const u8 class_commit[20] = { RDCU_CLASS_COMMIT };
static const char build[] = "RDCUDOS " RDCU_PKG_VERSION;    /* at most 31 characters */

#if RDCU_API_V09
static void xfer_copy_yield(void)
{
    if (rdcu_on_work_stack() && rdcu_budget_spent()) rdcu_park(rdcu_ms(), NULL);
}

static unsigned long xfer_now(void)
{
    return rdcu_ms();
}

static void xfer_info(unsigned long id, struct rdcu_xfer_dev *out)
{
    const struct rdcu_hcc_dev *slot;
    const struct RdcuHost *host;

    if (!id || id > RDCU_HCC_DEVS) return;
    slot = &rdcu_hcc_devs[id - 1];
    if (slot->dev == RDCU_NULL) return;
    host = slot->host;
    out->present = 1;
    out->generation = slot->xfer_gen;
    out->eligible = slot->xfer_state == HCC_XFER_READY &&
                    host->state == HCC_STARTED &&
                    !host->off && !host->failed && !host->retired && !rdcu_hcc_fenced &&
                    host->cancel == RDCU_CANCEL_NONE;
    out->vid = (unsigned short)slot->xfer_vid;
    out->pid = (unsigned short)slot->xfer_pid;
    out->max_transfer = slot->xfer_max;
    out->max_control = slot->xfer_control;
    out->queue_ok = (unsigned char)slot->xfer_queue;
}

/* Storage's block, BIOS, DOS unit and CD paths are backed by these
   registered functions or slots. Keep the refusal for this presentation,
   even if a unit is later removed. */
int rdcu_api_xfer_storage(u32 id, RDCU_DEV *dev)
{
    u32 uas;
    return MscBound(dev) || rdcu_stor_slots(id - 1, &uas) != 0;
}

static const struct rdcu_xfer_ops xfer_ops = { xfer_now, xfer_info, NULL };
#endif

void rdcu_api_xfer_tick(void)
{
#if RDCU_API_V09
    rdcu_xfer_tick();
#endif
}

void rdcu_api_init(const struct rdcu_params *p)
{
    sh = p->api_lin ? (struct rdcu_apish *)p->api_lin : NULL;
#if RDCU_API_V09
    rdcu_api_xfer_ops(&xfer_ops);
    rdcu_xfer_copy_yield(xfer_copy_yield);
    if (p->mode == RDCU_MODE_DOS && !(p->own & RDCU_SW_WIN))
        rdcu_xfd_init(p->pool_lin + p->pool_size, p->pool_phys + p->pool_size,
                      (p->flags >> 16) * 4096UL);
#endif
    start_ms = rdcu_ms();
    rdcu_stop_rows_use(ho_tables.stops);
    pci_last = (p->pci_mech & 1) ? p->pci_last : 0xFFFFFFFFUL;
    /* the mixer settings (record 0035, section 5): the shell read RDCUSND.VOL
       into the part of itself INIT discards, and the parser here makes the
       records in the image; they are kept for RDCU_FN_AUD_VOLS, and applied
       (sound's step S2) when a device whose key is theirs arrives */
    if (p->mode == RDCU_MODE_DOS) {
        const char *path = RDCU_INI_NAME;
        const char *text = NULL;
        u32 len = 0, n;
        rdcu_ini_logger(rdcu_log);
        /* the parameters after hand_lin are read only where the shell's mark is the one
           this image was built with: an older shell, whose parameters end at hand_lin,
           holds code where the mark and the three fields are, and is not read past it */
        if (p->params_magic == RDCU_PARAMS_MAGIC) {
            if (p->set_path_lin != 0) path = (const char *)p->set_path_lin;
            text = (const char *)p->set_lin;
            len = p->set_len;
        }
        n = (u32)rdcu_ini_read(text, len, path);
        rdcu_log("dos: mixer: ");
        rdcu_logu(n);
        rdcu_log(" settings record(s) from ");
        /* An empty path leaves the settings readable but gives writers no destination. */
        rdcu_log(*path ? path : RDCU_INI_NAME);
        rdcu_log("\n");
    }
}

void rdcu_api_info(struct rdcu_info *in)
{
    struct rdcu_usb_info u;
    u32 i, n;
    rdcu_usb_info(&u);
    in->state = (u8)(u.served ? RDCU_ST_SERVING : RDCU_ST_NOHC);
    in->contract = RDCU_HDR[11];        /* the image's header, +44 (record 0002, section 4.14) */
    in->opts = u.opts;
    in->own = u.own;
    for (i = 0; i < 20; i++) {
        in->core_commit[i] = core_commit[i];
        in->class_commit[i] = class_commit[i];
    }
    for (i = 0; build[i] && i < sizeof(in->build) - 1; i++) in->build[i] = build[i];
    in->hc_served = (u8)u.served;
    in->hc_left = (u8)(u.found > u.served ? u.found - u.served : 0);
    in->devices = (u8)u.devices;
    if (cb != NULL) {
        in->first_drive = cb->firstdrive;
        in->units = cb->nunits;
        n = (u32)blk_count();
        in->disks = (u8)n;
    }
    if (u.served) {
        in->keyboards = (u8)HidKeyboardCount();
        in->pointers = (u8)HidMouseCount();
    }
    in->pool_free = rdcu_os.heap_size - rdcu_os.heap_used;
    in->uptime_ms = rdcu_ms() - start_ms;
    in->cd_drives = (u8)cd_count();     /* the CD units up to the highest in use (record 0011, question 177) */
}

/* ---- the tree (RDCU_FN_USBTREE) ---- */

/* the device whose id is id (its index in the host's table plus 1) */
static RDCU_DEV *dev_of(u32 id)
{
    if (id == 0 || id > RDCU_HCC_DEVS) return RDCU_NULL;
    return rdcu_hcc_devs[id - 1].dev;
}

#define TR_DEVS         RDCU_HCC_DEVS
#define tr_dev(i)       (rdcu_hcc_devs[i].dev)
#define tr_on(i, h)     (rdcu_hcc_devs[i].dev != RDCU_NULL && rdcu_hcc_devs[i].host == (h))
#define disk_dev(d)     ((d)->owner)
static int stopped(u32 id);
#include "rdcuapiv.c"

/* a mark set by a stop holds while the device is the same presentation (its
   place's generation) and none of its disks is registered again (a medium the
   storage core saw come back) */
static int stopped(u32 id)
{
    int i, n = blk_count();
    if (id == 0 || id > RDCU_HCC_DEVS || ejected[id - 1] == 0 || ejected[id - 1] != rdcu_hcc_devs[id - 1].gen)
        return 0;
    for (i = 0; i < n; i++)
        if (blk_get(i)->owner == (u16)id) return 0;
    return 1;
}

/* a device's node, from what RdcuDevInfo gives: the descriptor's ids and
   class, the speed, the configuration's counts, and the serial decoded; the
   driver from what the glues bound (MscBound, HidFunction) or a hub by its
   class, a storage device's units and the drive letters of its disks, the
   mark of its stop; the address and a hub's ports are the device layer's,
   not RdcuDevInfo's, and stay 0 */
static void dev_node(struct rdcu_usbnode *o, u32 id, const RDCU_DEV_INFO *di, const struct RdcuHost *host)
{
    RDCU_DEV *d = dev_of(id);
    u32 uas = 0, f = d != RDCU_NULL ? HidFunction(d) : 0;
    const RDCU_U8 *dd = di->Device;
    dev_fill(o, id, di, host->type);
    if (d != RDCU_NULL && MscBound(d)) {
        o->luns = (u8)rdcu_stor_slots(id - 1, &uas);
        o->driver = (u8)(uas ? RDCU_UD_UAS : RDCU_UD_BOT);
    } else {
        o->driver = (u8)(dd[4] == 0x09 ? RDCU_UD_HUB : f & HIDSG_F_KEYBOARD ? RDCU_UD_KBD :
                         f & HIDSG_F_TABLET ? RDCU_UD_TABLET : f & HIDSG_F_MOUSE ? RDCU_UD_MOUSE : RDCU_UD_NONE);
    }
    letters_of(id, o->letters, sizeof(o->letters));
    if (stopped(id) || (!o->letters[0] && rdcu_stopped_dev(id - 1))) o->portstatus |= RDCU_PS_SAFE;
    serial_of(o->serial, sizeof(o->serial), di->Serial, di->SerialLength);
}

unsigned rdcu_api_tree(struct rdcu_usbnode *out, unsigned max)
{
    struct walk w;
    u32 i;
    w.out = out;
    w.max = max;
    w.n = 0;
    for (i = 0; i < rdcu_hcc_n && i < RDCU_HCC_MAX; i++) {
        const struct RdcuHost *h = &rdcu_hcc[i];
        struct rdcu_usbnode *o;
        if (h->vacant) continue;            /* a slot the hot plug's removal freed (section 4.47.4) */
        o = place(&w);
        if (o != NULL) {
            o->type = RDCU_UN_HC;
            o->id = (u16)(RDCU_ID_HC | i);
            o->hctype = hctype_of(h->type);
            o->pciloc = h->bdf;
            o->vid = (u16)h->id.Vendor;
            o->pid = (u16)h->id.Device;
            o->irq = (u8)hc_cfg(h->bdf, 0x3C, 1);
            if (o->irq == 0 || o->irq > 15) o->irq = 0xFF;
            o->mmio = h->bar;
        }
        dev_children(&w, h, RDCU_NULL, RDCU_ID_HC | i, 1);
    }
    return (unsigned)w.n;
}

/* ---- the Thunderbolt and USB4 view (RDCU_FN_TBTREE; design record 0034,
   section 7.1): rdcutb.c's nodes, the core's view converted by
   src/common/rdcutbn.c, as the seam form's (record 0002, section 4.47.4) ---- */
unsigned rdcu_api_tbt(struct rdcu_tbnode *out, unsigned max)
{
    return rdcu_tb_view(out, out != NULL ? max : 0);
}

int rdcu_stor_remove(u32 dev);  /* rdcuej.c: a device stopped for its removal, USB_OK or USB_ERR_ */

/* for rdcuej.c: whether the device at a place is the one it was: its place's
   generation, 0 none */
u32 rdcu_dev_gen(u32 dev)
{
    return dev < RDCU_HCC_DEVS && rdcu_hcc_devs[dev].dev != RDCU_NULL ? rdcu_hcc_devs[dev].gen : 0;
}

/* RDCU_FN_USBEJECT: rdcuej.c's answers as record 0012, section 6 gives them;
   a device of which a slot serves a BIOS disk RDCU_E_DENIED (question 222) */
unsigned short rdcu_api_eject(unsigned long id)
{
    int r;
    if (dev_of((u32)id) == RDCU_NULL) return RDCU_E_NODEV;
    r = rdcu_stor_remove((u32)id - 1);
    if (r == USB_OK) {
        ejected[id - 1] = rdcu_hcc_devs[id - 1].gen;
#if RDCU_API_V09
        rdcu_hcc_devs[id - 1].xfer_state |= HCC_XFER_STORAGE;
#endif
        return RDCU_E_OK;
    }
    if (r == RDCU_STOR_FULL) return RDCU_E_EJECT_FULL;
    return (unsigned short)(r == USB_ERR_PARAM ? RDCU_E_BADFN : r == USB_ERR_BUSY ? RDCU_E_DENIED :
                            r == USB_ERR_NODEV ? RDCU_E_NODEV : RDCU_E_IO);
}

/* ---- the controllers (RDCU_FN_HCS) ---- */

struct hc_pci {
    u32 bdf, id, class_rev;
    u8 type;
};

/* the PCI BIOS's last bus, or the later one the hot plug reached; FFFFFFFFh without
   configuration mechanism #1 */
static u32 hc_last_bus(void)
{
    u32 reached = rdcu_os_pci_last();
    if (pci_last == 0xFFFFFFFFUL) return pci_last;
    return reached != 0xFFFFFFFFUL && reached > pci_last ? reached : pci_last;
}

static int next_hc_pci(u32 *next, struct hc_pci *pci)
{
    u32 last = hc_last_bus();
    while (last != 0xFFFFFFFFUL && *next < 0x10000UL &&
           (*next >> 8) <= last) {
        u32 bdf = (*next)++;
        u32 id = hc_cfg(bdf, 0, 4), cls, class_rev;
        u8 type;

        if (!(bdf & 7) && (!id || id == 0xFFFFFFFFUL ||
                           !(hc_cfg(bdf, 0x0E, 1) & 0x80)))
            *next = bdf + 8;
        if (!id || id == 0xFFFFFFFFUL) continue;
        class_rev = hc_cfg(bdf, 8, 4);
        cls = class_rev >> 8;
        type = (u8)((cls >> 4) & RDHO_PCI_TYPE_MAX);
        if (cls != RDHO_PCI_CLASS(type)) continue;

        pci->bdf = bdf;
        pci->id = id;
        pci->class_rev = class_rev;
        pci->type = type;
        return 1;
    }
    return 0;
}

unsigned rdcu_api_hcs(struct rdcu_hc *out, unsigned max)
{
    u32 next = 0, n = 0, i, k;
    struct hc_pci pci;

    while (next_hc_pci(&next, &pci)) {
        u32 bdf = pci.bdf, bar, hi = 0, why;
        const struct RdcuHost *h = NULL;
        struct rdcu_hc *o = out != NULL && n < max ? &out[n] : NULL;

        n++;
        if (o == NULL) continue;
        o->type = (u8)(pci.type + 1);
        o->pciloc = (u16)bdf;
        o->vid = (u16)pci.id;
        o->did = (u16)(pci.id >> 16);
        o->irq = (u8)hc_cfg(bdf, 0x3C, 1);
        if (o->irq == 0 || o->irq > 15) o->irq = 0xFF;
        bar = hc_cfg(bdf, pci.type == 0 ? 0x20 : 0x10, 4);
        if (!(bar & 1) && ((bar >> 1) & 3) == 2) hi = hc_cfg(bdf, 0x14, 4);
        o->base = bar & ((bar & 1) ? ~3UL : ~0xFUL);
        o->base_hi = hi;
        o->ehci = 0xFF;
        o->node = 0xFF;
        o->why = RDCU_HCW_TAKEN;
        /* the record of the controller there now: not a slot the hot
           plug freed, and one it took out and kept only where no
           other is (section 4.47.4) */
        for (i = 0; i < rdcu_hcc_n && i < RDCU_HCC_MAX; i++)
            if (rdcu_hcc[i].bdf == bdf && !rdcu_hcc[i].vacant && (h == NULL || h->retired)) {
                h = &rdcu_hcc[i];
                o->node = (u8)i;
            }
        if (h == NULL) {
            /* left by a switch, the loader or the BIOS rules, else above 4 GB or not taken */
            why = rdcu_hc_why(bdf, (pci.class_rev >> 8) & 0xFF);
            o->why = (u8)why;
            if (why == RDCU_HW_LOADER) o->why = RDCU_HCW_TAKEN;
            o->state = (u8)(why == RDCU_HW_LOADER ?
                            RDCU_HC_KEPTOFF : why == RDCU_HW_BOOTDISK ? RDCU_HC_BIOS :
                            why != RDCU_HW_TAKEN ? RDCU_HC_SWITCH :
                            hi != 0 ? RDCU_HC_ABOVE4G : RDCU_HC_NOTTAKEN);
        } else {
            o->state = (u8)(h->state == HCC_STARTED ? RDCU_HC_SERVED :
                            h->dma_kept ? RDCU_HC_KEPTOFF :
                            h->state == HCC_FAILED ? RDCU_HC_FAILED :
                            h->state == HCC_STOPPED ? RDCU_HC_STOPPED :
                            hi != 0 ? RDCU_HC_ABOVE4G : RDCU_HC_NOTTAKEN);
        }
    }
    /* a companion's EHCI, by its group in rdcuos.c's table: the host's table,
       since a controller the core serves keeps no companion link in it */
    for (i = 0; out != NULL && i < n && i < max; i++) {
        u32 g;
        if (out[i].type != RDCU_HCT_UHCI && out[i].type != RDCU_HCT_OHCI) continue;
        g = rdcu_hide_group(out[i].pciloc);
        if (g == out[i].pciloc) continue;
        for (k = 0; k < n && k < max; k++)
            if (out[k].pciloc == (u16)g) out[i].ehci = (u8)k;
    }
    return (unsigned)n;
}

/* the BIOS data area's keyboard flags, 40:17h, which a host test models */
#ifndef RDCU_BIOS_LOCKS
#define RDCU_BIOS_LOCKS (*(volatile u8 *)0x417)
#endif

/* ---- the input devices (RDCU_FN_INPUT): the devices of the host's table whose
   HID instances the glue lists as a keyboard, a mouse or a tablet (HidFunction,
   the seam's bits) ---- */

void rdcu_api_input(struct rdcu_input *in)
{
    struct rdcu_usb_info u;
    u32 i, f = rdcu_kq_flags(), n = 0, b;
    rdcu_usb_info(&u);
    if (u.served) {
        in->keyboards = (u8)HidKeyboardCount();
        in->pointers = (u8)HidMouseCount();
    }
    for (i = 0; i < RDCU_HCC_DEVS && n < RDCU_IN_MAXDEV; i++) {
        u8 k = 0;
        if (rdcu_hcc_devs[i].dev == RDCU_NULL) continue;
        b = HidFunction(rdcu_hcc_devs[i].dev);
        if (b & HIDSG_F_KEYBOARD) k |= RDCU_IN_KBD;
        if (b & HIDSG_F_MOUSE) k |= RDCU_IN_MOUSE;
        if (b & HIDSG_F_TABLET) k |= RDCU_IN_TABLET;
        if (!k) continue;
        in->dev[n].id = (u16)(i + 1);
        in->dev[n].kinds = k;
        n++;
    }
    in->ndev = (u8)n;
    in->locks = (u8)(RDCU_BIOS_LOCKS & 0x70);
    in->speed = (u16)(rdcu_mspeed ? (u32)rdcu_mspeed * 2 : 100);
    in->mflags = (u16)f;
    in->wheel = (u16)rdcu_kq_wheel();
    in->flags = (u16)((u.opts & OPT_NOHID ? RDCU_INF_NOHID : 0) | (u.opts & OPT_NOKBC ? RDCU_INF_NOKBC : 0) |
                      (in->wheel & 1 ? RDCU_INF_WHEEL : 0) | (f & 0x2000 ? RDCU_INF_WINMBOX : 0) |
                      (f & 0x0800 ? RDCU_INF_AUXBIOS : 0) | (f & 0x1000 ? RDCU_INF_MBOX : 0));
}


u32 rdcu_ho_media(u32 drive)
{
    unsigned n = 0, first = 0, i;

    if (drive >= 26 || rdcu_api_units(&n, &first) == NULL ||
        cb->nunits != n || (n && first + n > 26))
        return RDCU_TR_IDLE;
    /* Every letter in this range belongs to the driver, including empty slots. */
    if (drive >= first && drive < first + n)
        return RDCU_TR_HO_MEDIA_SERVED;

    /* DOS may also have mounted a partition on a BIOS disk we now serve. */
    if (cb->nmounted <= sizeof(cb->mounted) / sizeof(cb->mounted[0])) {
        for (i = 0; i < cb->nmounted; i++) {
            unsigned bios = cb->mounted[i].biosdrv;
            u32 low, high;

            if (cb->mounted[i].pad[0] == drive && bios >= RDHO_BIOS_FIRST &&
                bios < RDHO_BIOS_FIRST + CB_MAXBIOS &&
                rdcu_stor_bios_disk(bios - RDHO_BIOS_FIRST, &low, &high) != NULL)
                return RDCU_TR_HO_MEDIA_SERVED;
        }
    }
    return RDCU_TR_HO_MEDIA_CLEAR;
}

/* The offer's rows, too large for the resident part. Windows leaves the locked XMS block
   this image is in alone, and the VxD reads them by their physical address. */
/* Windows is given a disk's letter back only at the place DOS had the disk. */
static void device_place(u32 i, u32 *port, u32 *route)
{
    *port = *route = 0;
    if (i != 0 && i <= RDCU_HCC_DEVS && rdcu_hcc_devs[i - 1].dev != RDCU_NULL && rdcu_hcc_devs[i - 1].host != NULL)
        (void)rdcu_place(rdcu_hcc_devs[i - 1].dev, rdcu_hcc_devs[i - 1].host->bdf, port, route);
}

static void disk_place(const struct blkdev *disk, u32 *port, u32 *route)
{
    device_place(disk->owner, port, route);
}

/* a storage slot's place, for the devices stopped (src/common/rdcustop.c) */
int rdcu_slot_place(int slot, u32 *port, u32 *route)
{
    SCSI_SLOT_INFO si;
    UsbScsiGetSlot(slot, &si);
    if (si.DevIndex == 0xFF) return 0;
    device_place((u32)si.DevIndex + 1, port, route);
    return *port != 0;
}

/* design record 0002, section 4.55: what the Windows driver told back, taken once: its
   marks in place of DOS's, so that what it told or made good does not come back */
static void ho_told(void)
{
    if (!(ho_tables.lost.word & RDHO_LOST_KNOWN)) return;
    ho_tables.lost.word = 0;
    lost_from_tables(&ho_tables.lost);
}

/* Record 0046, section 9.8: whether device id (RDCU_FN_USBTREE's) is bound over UAS. */
static int device_uas(u32 id)
{
    SCSI_SLOT_INFO si;
    ULONG i;

    for (i = 0; id && i < UsbScsiSlotCount; i++) {
        UsbScsiGetSlot((int)i, &si);
        if (si.Present && si.DevIndex != 0xFF && si.DevIndex + 1U == id && si.Protocol == 0x62)
            return 1;
    }
    return 0;
}

/* The timed call excludes DOS changes to the table until the copy is done. */
static int snapshot_units(RDHO_BLOCK *offer)
{
    unsigned n = 0, first = 0, i;
    const struct rdcu_unit *units = rdcu_api_units(&n, &first);

    /* The public view clamps a bad source count. An offer must carry all units. */
    if ((cb != NULL && cb->nunits != n) || n > RDHO_UNIT_MAX ||
        (n && first + n > 26))
        return 0;

    memset(ho_tables.units, 0, sizeof(ho_tables.units));
    for (i = 0; i < n; i++) {
        const struct rdcu_unit *src = &units[i];
        RDHO_UNIT *dst = &ho_tables.units[i];

        dst->letter = (u8)(first + i);
        dst->type = src->type;
        dst->state = src->state;
        dst->partition = src->part;
        dst->key = src->key;
        dst->key2 = src->key2;
        dst->start.low = src->lba;
        dst->start.high = src->lba_hi;
        dst->sectors = src->sectors;
        dst->serial = src->serial;
        dst->media_generation = src->gen;
        if (src->state & US_PRESENT) {
            const struct blkdev *disk = blk_get(src->disk);
            if (disk != NULL) {
                dst->crc = disk->crc0;
                disk_place(disk, &dst->port, &dst->route);
                if (device_uas(disk->owner)) dst->transport = RDHO_UNIT_UAS;
            }
        }
    }
    offer->header.unit_count = (u8)n;
    return 1;
}

static u32 snapshot_bios(RDHO_BLOCK *offer)
{
    unsigned i, count = 0, n = cb != NULL ? cb->nbios : 0;

    if (n > CB_MAXBIOS || n > RDHO_BIOS_MAX)
        return RDCU_TR_HO_BIOS_COUNT;

    memset(ho_tables.bios, 0, sizeof(ho_tables.bios));
    for (i = 0; i < n; i++) {
        const u8 *geom = cb->biosgeom[i];
        u32 low, high;
        const struct blkdev *disk = rdcu_stor_bios_disk(i, &low, &high);
        RDHO_BIOS *row;
        unsigned cylinders;

        if (disk == NULL) continue;
        cylinders = geom[0] | ((unsigned)geom[1] << 8);
        if (cylinders > RDHO_BIOS_CYL_MAX || geom[3] > RDHO_BIOS_SPT_MAX)
            return RDCU_TR_HO_BIOS_GEOM;
        /* The shell's byte-sized head count wraps when BIOS DH is FFh. */
        if (!geom[2] && (cylinders || geom[3]))
            return RDCU_TR_HO_BIOS_HEADS;
        if (low == 0 && high == 0)
            return RDCU_TR_HO_BIOS_CAPACITY;

        row = &ho_tables.bios[count++];
        row->drive = (u8)(RDHO_BIOS_FIRST + i);
        row->state = (u8)(RDHO_BIOS_SERVED | (device_uas(disk->owner) ? RDHO_BIOS_UAS : 0));
        row->cylinders = (u16)cylinders;
        row->heads = geom[2];
        row->sectors_per_track = geom[3];
        row->key = disk->key;
        row->key2 = disk->key2;
        row->capacity.low = low;
        row->capacity.high = high;
        row->crc = disk->crc0;
        disk_place(disk, &row->port, &row->route);
    }
    offer->header.bios_count = (u8)count;
    return RDCU_TR_HO_SNAPSHOT;
}

static int snapshot_pci_row(RDHO_BLOCK *offer, const struct hc_pci *pci)
{
    unsigned i, count = offer->header.pci_count;
    u32 subsystem;
    RDHO_PCI *row;

    if (count >= RDHO_PCI_MAX || offer->header.pci_mechanism != 1 ||
        pci->type > RDHO_PCI_TYPE_MAX ||
        (pci->class_rev >> 8) != RDHO_PCI_CLASS(pci->type))
        return 0;
    for (i = 0; i < count; i++)
        if (ho_tables.pci[i].bdf == pci->bdf)
            return 0;

    row = &ho_tables.pci[count];
    row->bdf = (u16)pci->bdf;
    row->type = pci->type;
    row->disposition = RDHO_EXCLUDED;
    row->vendor = (u16)pci->id;
    row->device = (u16)(pci->id >> 16);
    row->class_code = (u8)(pci->class_rev >> 24);
    row->subclass = (u8)(pci->class_rev >> 16);
    row->interface_code = (u8)(pci->class_rev >> 8);
    row->revision = (u8)pci->class_rev;
    row->reserved[0] = (u8)rdcu_hc_why(pci->bdf, row->interface_code);    /* for Windows' tree (record 0010, section 24.3) */
    for (i = 0; i < 6; i++)
        row->bar[i] = hc_cfg(pci->bdf, 0x10 + i * 4, 4);
    subsystem = hc_cfg(pci->bdf, 0x2C, 4);
    row->subsystem_vendor = (u16)subsystem;
    row->subsystem_device = (u16)(subsystem >> 16);
    offer->header.pci_count++;
    return 1;
}

/* The free memory holds the hand-over only without the hot plug's xHCIs. */
static int dock_short;

static int snapshot_pci(RDHO_BLOCK *offer)
{
    u32 next = 0, last;
    struct hc_pci pci;

    memset(ho_tables.pci, 0, sizeof(ho_tables.pci));
    offer->header.pci_count = 0;
    offer->header.pci_mechanism = pci_last != 0xFFFFFFFFUL;
    last = dock_short ? pci_last : hc_last_bus();
    offer->header.last_bus = offer->header.pci_mechanism ? (u8)last : 0;
    /* the enhanced mode driver takes the offer only where its two bus limits agree: the
       setting is the header's, the bus the hot plug reached but for a dock left out */
    if (offer->header.pci_mechanism) ho_tables.settings.entries[RDCU_SET_MAX_PCI_BUS].value = last;
    while (next_hc_pci(&next, &pci)) {
        /* the dock is not offered: nor is the range the hot plug numbered */
        if (dock_short && (pci.bdf >> 8) > pci_last) break;
        if (!snapshot_pci_row(offer, &pci)) {
            /* a full table: what lies past the PCI BIOS's last bus, reached by the hot
               plug, comes last in bus order and is left out rather than fail the offer */
            if (offer->header.pci_count >= RDHO_PCI_MAX && (pci.bdf >> 8) > pci_last) break;
            return 0;
        }
    }
    return 1;
}

/* The drives of the CD device's units, so that each keeps its unit, and with it the
   letter MSCDEX gave it. */
static void snapshot_cds(void)
{
    unsigned i;

    memset(ho_tables.cds, 0, sizeof(ho_tables.cds));
    for (i = 0; i < RDHO_CD_MAX; i++) {
        const struct blkdev *drive = cd_unit((int)i);
        RDHO_CD *row = &ho_tables.cds[i];

        if (drive == NULL) continue;
        row->present = 1;
        row->key = drive->key;
        row->key2 = drive->key2;
        device_place(rdcu_cd_device((int)i), &row->port, &row->route);
        if (device_uas(rdcu_cd_device((int)i))) row->transport = RDHO_UNIT_UAS;
    }
}

/* The classes' settings by name: what OsGetConfig answers them here, so only
   those the settings file or a switch gave a value. */
static void snapshot_named(void)
{
    static const struct { u8 id, key; } named[] = {
#define RDHO_NAMED_KEY(n, key, name) { n, RDCU_INI_##key##_ID },
        RDHO_NAMED_LIST(RDHO_NAMED_KEY)
#undef RDHO_NAMED_KEY
    };
    typedef char named_fit_[sizeof(named) / sizeof(named[0]) <= RDHO_NAMED_MAX ? 1 : -1];
    unsigned i, n = 0;

    for (i = 0; i < sizeof(named) / sizeof(named[0]); i++) {
        const struct rdcu_ini_row *row = rdcu_ini_key(named[i].key);

        if (row == NULL) continue;
        ho_tables.named[n].id = named[i].id;
        ho_tables.named[n++].value = row->value;
    }
}

static int snapshot_settings(RDHO_SETTINGS *dst, u32 switches, const RDCU_SETTING *table, unsigned count)
{
    unsigned i;

    if (count > RDHO_SETTING_MAX)
        return 0;

    dst->opts = rdcu_opts;
    dst->opts2 = rdcu_opts2;
    dst->log_level = (u8)rdcu_api_getopt(RDCU_OPT_DEBUG);
    dst->pointer_speed = (u16)rdcu_api_getopt(RDCU_OPT_SPEED);
    dst->slot_request = cb ? cb->slotreq : 0;
    dst->ownership = switches & RDHO_SW_WIN;
    if (rdcu_own & RDCU_SW_IRQ)
        dst->ownership |= RDHO_SW_IRQ;
    if (rdcu_own & RDCU_SW_NOSER)
        dst->ownership |= RDHO_SW_NOSER;
    if (rdcu_own & RDCU_SW_NOSND)
        dst->ownership |= RDHO_SW_NOSND;
    if (rdcu_own & RDCU_SW_NOCAM)
        dst->ownership |= RDHO_SW_NOCAM;
    if (count > RDCU_SET_HUB_MULTI_TT && table[RDCU_SET_HUB_MULTI_TT].Value)
        dst->ownership |= RDHO_SW_MULTITT;
    dst->bridge = sh != NULL && sh->wcb_st == 1 ? sh->wcb_lin : 0;
    dst->uas_bot_drive = RdcuClChSetting("RdcUsbDosBotDrive", 0);
    dst->uas_flags = (u8)(RdcuClChSetting("RdcUsbDosNoUas", 0) ? RDHO_UAS_OFF : 0);
    dst->version = RDCU_SET_TABLE_VERSION;
    dst->count = (u16)count;
    memset(dst->entries, 0, sizeof(dst->entries));
    for (i = 0; i < count; i++) {
        dst->entries[i].id = table[i].Id;
        dst->entries[i].value = table[i].Value;
        dst->entries[i].state = rdho_setting_state(table[i].Id, dst->opts);
    }
    return 1;
}

static u32 snapshot_offer(RDHO_BLOCK *offer)
{
    RDCU_SETTING table[RDCU_SET_COUNT];
    u32 result;
    unsigned i;

    rdcu_svc_settings(table);
    ho_told();                          /* before the tables are written anew */
    /* all but the devices stopped, which last past a session of Windows */
    memset(&ho_tables, 0, offsetof(RDHO_TABLES, stops));
    for (i = 0; i < RDHO_NVME_MAX; i++)
        ho_tables.nvme[i].bdf = RDHO_NVME_NONE;
    if (!snapshot_settings(&ho_tables.settings, offer->header.switches, table, RDCU_SET_COUNT) ||
        !snapshot_units(offer))
        return RDCU_TR_IDLE;
    result = snapshot_bios(offer);
    if (result != RDCU_TR_HO_SNAPSHOT)
        return result;
    snapshot_cds();
    snapshot_named();
    return snapshot_pci(offer) ? RDCU_TR_HO_SNAPSHOT : RDCU_TR_IDLE;
}

static u8 ho_keep;               /* set by an offer's snapshot, for its stop */

/* Whether this snapshot's stop keeps the hot plug's controllers for Windows. */
static int ho_keeps(u32 snapshot)
{
    return snapshot == RDCU_TR_HO_SNAPSHOT && !dock_short;
}

int rdcu_ho_keep_take(void)
{
    int keep = ho_keep;

    ho_keep = 0;
    return keep;
}

u32 rdcu_ho_snapshot(u32 linear)
{
    u32 r;

    if (linear < RDHO_LOW || linear > RDHO_HIGH - RDHO_SIZE)
        return RDCU_TR_IDLE;
    r = snapshot_offer((RDHO_BLOCK *)linear);
    ho_keep = (u8)ho_keeps(r);
    return r;
}

static u8 handover_disposition(const RDHO_PCI *row, u32 ownership)
{
    const struct RdcuHost *h = NULL;
    u32 i, bar = row->bar[0];
    u32 why = rdcu_hc_why(row->bdf, row->interface_code);

    if (rdcu_hc_left(rdcu_hc_leave(rdcu_opts), row->type))
        return RDHO_EXCLUDED;
    if (why == RDCU_HW_LOADER)
        return RDHO_LEFT_OFF;
    if (why != RDCU_HW_TAKEN)
        return RDHO_EXCLUDED;
    /* The same window limits as hcc_take, using only the captured BARs. */
    if (row->type == HCC_UHCI ? !(row->bar[4] & 1) || !(row->bar[4] & 0xFFE0) :
        (bar & 1) || !(bar & ~0xFUL) || (((bar >> 1) & 3) == 2 && row->bar[1]))
        return RDHO_EXCLUDED;

    for (i = 0; i < rdcu_hcc_n; i++)
        if (rdcu_hcc[i].bdf == row->bdf && !rdcu_hcc[i].vacant) {
            h = &rdcu_hcc[i];
            if (!h->retired) break;
        }

    if (h != NULL && (h->off || h->retired || h->dma_kept))
        return RDHO_LEFT_OFF;
    if (h == NULL)
        return RDHO_EXCLUDED;
    if (h->state == HCC_FOUND)
        return ownership & RDHO_SW_WIN ? RDHO_CANDIDATE : RDHO_EXCLUDED;
    if (h->state == HCC_REFUSED)
        return RDHO_EXCLUDED;

    /* STOPPED includes the failed-halt path. The APM answer also allows
       a global fence. Require this function's successful hand-back. */
    if (h->state == HCC_STOPPED && !rdcu_hcc_fenced &&
        h->id.Vendor == row->vendor && h->id.Device == row->device &&
        h->id.Class == RDHO_PCI_CLASS(row->type) && h->id.Revision == row->revision &&
        ((h->bios_outcome >= RDCU_BIOS_NOTIFIED && h->bios_outcome <= RDCU_BIOS_NO_PROTOCOL) ||
         h->bios_outcome == RDCU_BIOS_NOT_ACQUIRED || h->bios_outcome == RDCU_BIOS_NO_CAPABILITY))
        return RDHO_RELEASED;
    return RDHO_LEFT_OFF;
}

#ifdef RDCU_TEST_HO19
/* The shell's 1605h classify call returns only after these lines have
   reached the normal log sink. Keep the resident shell's trace small. */
static void handover_log(const RDHO_BLOCK *offer)
{
    const RDHO_SETTINGS *s = &ho_tables.settings;
    unsigned i;

    rdcu_logf(0, "HO19 COUNTS %02lX %02lX %02lX %02lX %02lX\n",
              (u32)offer->header.pci_count, (u32)offer->header.unit_count,
              (u32)offer->header.bios_count, (u32)offer->header.pci_mechanism, (u32)offer->header.last_bus);
    for (i = 0; i < offer->header.pci_count; i++) {
        const RDHO_PCI *p = &ho_tables.pci[i];
        rdcu_logf(0, "HO19 PCI %04lX %02lX %02lX %04lX %04lX %02lX%02lX%02lX%02lX "
                     "%08lX %08lX %08lX %08lX %08lX %08lX %04lX %04lX\n",
                  (u32)p->bdf, (u32)p->type, (u32)p->disposition, (u32)p->vendor, (u32)p->device,
                  (u32)p->class_code, (u32)p->subclass, (u32)p->interface_code, (u32)p->revision,
                  p->bar[0], p->bar[1], p->bar[2], p->bar[3], p->bar[4], p->bar[5],
                  (u32)p->subsystem_vendor, (u32)p->subsystem_device);
    }
    rdcu_logf(0, "HO19 SETTINGS %08lX %08lX %08lX %04lX %02lX %02lX %04lX %04lX\n",
              s->opts, s->opts2, s->ownership, (u32)s->pointer_speed, (u32)s->log_level,
              (u32)s->slot_request, (u32)s->version, (u32)s->count);
    for (i = 0; i < s->count; i++)
        rdcu_logf(0, "HO19 SET %08lX %08lX %08lX\n",
                  s->entries[i].id, s->entries[i].value, s->entries[i].state);
    rdcu_log_drain(0xFFFFFFFFUL);
}
#endif

u32 (*rdcu_ho_irq_line)(u32 bdf, u32 segment);

static void classify_row(RDHO_PCI *row, u32 ownership, u32 segment, u32 irq)
{
    u32 line = 0;

    row->disposition = handover_disposition(row, ownership);
    if (irq && rdcu_ho_irq_line && (ownership & RDHO_SW_IRQ))
        line = rdcu_ho_irq_line(row->bdf, segment);
    row->irq_line = (u8)line;
    row->irq_owner = line ? RDHO_IRQ_EXCLUSIVE : RDHO_IRQ_UNOWNED;
}

/* The memory the shell offers, before the stop. It has written a mark through the XMS
   handle in each page: the page's address and a few low bits, the first mark in tables_phys.
   Found here through this image's own page tables, they show that the address is physical. */
static u32 prove_memory(const RDHO_BLOCK *offer)
{
    u32 done, mark;

    if ((offer->dma_phys & 4095) || (offer->dma_bytes != RDHO_DMA_BYTES && offer->dma_bytes != RDHO_DMA_DOCK_BYTES) ||
        offer->tables_phys - offer->dma_phys > 4095)
        return RDCU_TR_IDLE;
    for (done = 0; done < offer->dma_bytes; done += 4096)
        if (rdcu_plt_peek(offer->dma_phys + done, (unsigned char *)&mark, sizeof(mark)) != sizeof(mark) ||
            mark != offer->tables_phys + done)
            return RDCU_TR_IDLE;
    return RDCU_TR_HO_DMA_PROVED;
}

u32 rdcu_ho_dma(u32 linear)
{
    if (linear < RDHO_LOW || linear > RDHO_HIGH - RDHO_SIZE)
        return RDCU_TR_IDLE;
    return prove_memory((const RDHO_BLOCK *)linear);
}

/* Whether Windows can start with its USB driver in it, asked before anything is reserved: an
   offer that leaves Windows too little would end its start. Every xHCI counts that could be
   offered. Also asked under /NOVXD, for the line in the log alone. */
static int memory_short;

static u32 memory_for_windows(RDHO_BLOCK *offer)
{
    u32 largest = offer->tables_phys & 0xFFFF, total = offer->tables_phys >> 16;
    u32 windows = offer->header.target == RDHO_WIN30 ? RDHO_NEED_WIN30_KB : RDHO_NEED_WIN31_KB;
    u32 driver = RDHO_NEED_VXD_KB + RDHO_NEED_BUFFER_KB + RDHO_NEED_HEAP_KB + RDHO_NEED_DMA_KB, i, need, dock = 0;
    u32 extra = (RDHO_DMA_DOCK_BYTES - RDHO_DMA_BYTES) / 1024;
    int hot = 0;

    for (i = 0; i < rdcu_hcc_n; i++) {
        if (rdcu_hcc[i].vacant || rdcu_hcc[i].off || rdcu_hcc[i].retired) continue;
        if (rdcu_hcc[i].hp) hot = 1;
        if (rdcu_hcc[i].type == HCC_XHCI) {
            driver += RDHO_NEED_XHCI_KB;
            if (rdcu_hcc[i].hp) dock += RDHO_NEED_XHCI_KB;
        }
    }
    need = windows + driver + RDHO_NEED_MARGIN_KB;
    /* a dock's xHCI never costs the computer's own controllers their hand-over */
    dock_short = dock && total < need && total >= need - dock && largest >= RDHO_NEED_DMA_KB;
    if (dock_short) {
        need -= dock;
        driver -= dock;
        rdcu_log("dos: a dock's controllers are not offered to Windows: too little memory for them\n");
    }
    memory_short = total < need || largest < RDHO_NEED_DMA_KB;
    /* a dock's controllers get a second MB of the block where the memory holds it
       (record 0034, section 4.5); else they share the first, bounded */
    if (hot && !dock_short && total >= need + extra && largest >= RDHO_NEED_DMA_KB + extra) {
        need += extra;
        driver += extra;
        offer->dma_bytes = RDHO_DMA_DOCK_BYTES;
    }
    rdcu_logf(0, "dos: memory for Windows: free XMS %lu KB, largest block %lu KB; needed %lu KB: Windows %lu, "
                 "its USB driver %lu, margin %lu: ", total, largest, need, windows, driver, RDHO_NEED_MARGIN_KB);
    if (memory_short) rdcu_log("too little, no hand-over\n");
    else rdcu_log("enough\n");
    return memory_short ? RDCU_TR_IDLE : RDCU_TR_HO_MEMORY_OK;
}

u32 rdcu_ho_memory(u32 linear)
{
    if (linear < RDHO_LOW || linear > RDHO_HIGH - RDHO_SIZE)
        return RDCU_TR_IDLE;
    return memory_for_windows((RDHO_BLOCK *)linear);
}

/* What DOS says after Windows (section 22.7), kept here and not in the resident part. */
static const char notice_win30[] =
    "USB was not available while Windows 3.0 ran in 386 enhanced mode. USB is served\r\n"
    "again now. Under Windows 3.0, USB devices work in standard mode (WIN /S).\r\n";
static const char notice_win30_only[] =
    "USB was not available while Windows 3.0 ran in 386 enhanced mode. USB stays\r\n"
    "off, as /WIN asks.\r\n";
static const char notice_memory[] =
    "USB was not available in Windows: too little extended memory was free. USB is\r\n"
    "served again now.\r\n";
static const char notice_memory_only[] =
    "USB was not available in Windows: too little extended memory was free. USB\r\n"
    "stays off, as /WIN asks.\r\n";
static const char notice_off[] = "RDCUDOS: USB is off until the PC is restarted.\r\n";
static const char notice_never[] =
    "RDCUDOS: Windows ended before its USB driver started. USB is served again now.\r\n"
    "If Windows reported too little memory, remove other device= lines from the\r\n"
    "[386Enh] section of SYSTEM.INI, or start RDCUDOS with /NOVXD.\r\n";
static const char notice_never_only[] =
    "RDCUDOS: Windows ended before its USB driver started. USB stays off, as /WIN\r\n"
    "asks. If Windows reported too little memory, remove other device= lines from\r\n"
    "the [386Enh] section of SYSTEM.INI, or start RDCUDOS with /NOVXD.\r\n";

#define NOTICE_START_MS 5000UL
static struct {
    u8 win30, memory, only, waiting;    /* what the last offer was for, until it is answered */
    u8 offered;                         /* Windows got an offer, not a decline by DOS */
    u8 rows;
    u32 since;
    const char *text;
    const char *start, *unsaid;         /* the words chosen; those still waiting when Windows ends again */
    const volatile RDHO_BLOCK *offer;
} notice;

/* The shell's revocation leaves the VxD's terminal answer. None after Windows 3.0: it had
   declined, or never came as far as a controller. */
static int windows_never_started_us(void)
{
    return notice.offered && notice.offer->result.phase == RDHO_PENDING;
}

static int windows_had_no_usb(void)
{
    return (notice.win30 || notice.memory || windows_never_started_us()) && notice.offer->result.terminal == 0;
}

static void notice_begin(const RDHO_BLOCK *offer)
{
    notice.offer = offer;
    notice.memory = notice.offered = 0;
    notice.win30 = offer->header.target == RDHO_WIN30;
    notice.only = (offer->header.switches & RDHO_SW_WIN) != 0;
    notice.rows = offer->header.pci_count;
}

/* The rows of the controllers the hot plug added (record 0034, section 4.5):
   marked, polled, and none beyond what the enhanced mode driver serves. */
static void plugged_rows(unsigned rows)
{
    unsigned i, k, n = 0;

    for (i = 0; i < rows; i++) {
        u8 was = ho_tables.pci[i].disposition;
        n += was == RDHO_RELEASED || was == RDHO_CANDIDATE;
    }
    for (i = 0; i < rows; i++) {
        RDHO_PCI *row = &ho_tables.pci[i];
        for (k = 0; k < rdcu_hcc_n; k++)
            if (rdcu_hcc[k].bdf == row->bdf && rdcu_hcc[k].hp && !rdcu_hcc[k].vacant) break;
        if (k == rdcu_hcc_n) continue;
        row->reserved[1] = RDHO_ROW_PLUGGED;
        row->irq_line = 0;
        row->irq_owner = RDHO_IRQ_UNOWNED;
    }
    for (i = 0; i < rows && n > RDHO_START_MAX; i++) {
        RDHO_PCI *row = &ho_tables.pci[rows - 1 - i];
        if (row->reserved[1] && row->disposition == RDHO_RELEASED) {
            row->disposition = RDHO_EXCLUDED;
            n--;
        }
    }
}

/* A dock's NVMe controllers, stopped clean just now (record 0010, section 25). */
static void nvme_rows(u32 generation)
{
    struct rdcu_nv_offered o;
    unsigned i;

    for (i = 0; i < RDHO_NVME_MAX; i++) {
        RDHO_NVME *row = &ho_tables.nvme[i];

        memset(row, 0, sizeof(*row));
        row->bdf = RDHO_NVME_NONE;
        if (!rdcu_nv_offered(i, &o)) continue;
        row->bdf = o.bdf;
        row->vendor = o.vendor;
        row->device = o.device;
        row->class_rev = (u32)o.class_rev;
        row->bar0 = (u32)o.bar0;
        row->barlen = (u32)o.barlen;
        row->generation = generation;
        row->pages_pa = (u32)o.pages_pa;
        row->bounce_pa = (u32)o.bounce_pa;
    }
}

int rdcu_ho_nv_unsafe(unsigned i)
{
    return i < RDHO_NVME_MAX && (ho_tables.nvme[i].flags & RDHO_NVME_UNSAFE) != 0;
}

/* After the stop: what became of each controller, and the tables finished under the
   generation the shell gave the offer. */
/* the block offered last, where the Windows driver says which BIOS disks it kept */
static const RDHO_BLOCK *kept_offer;

u32 rdcu_ho_kept(void)
{
    return kept_offer != NULL ? kept_offer->header.reserved1 : 0;
}

void rdcu_ho_forget(void)
{
    kept_offer = NULL;
}

/* the marks into the tables, after the stop and its flush */
static void ho_lost(void)
{
    rdcu_stor_losses();
    lost_to_tables(&ho_tables.lost);
    blk_lost_sync = ho_told;
}

static u32 classify_offer(RDHO_BLOCK *offer)
{
    /* Windows 3.0 uses no line (record 0010, section 22.7). */
    u32 irq = offer->header.target == RDHO_WIN31;
    unsigned i;

    if (offer->header.pci_count > RDHO_PCI_MAX || !offer->header.generation)
        return RDCU_TR_IDLE;
    notice_begin(offer);
    notice.offered = 1;
    offer->eligible = 0;
    for (i = 0; i < offer->header.pci_count; i++)
        classify_row(&ho_tables.pci[i], ho_tables.settings.ownership, offer->resident_segment, irq);
    plugged_rows(offer->header.pci_count);
    nvme_rows(offer->header.generation);
    for (i = 0; i < offer->header.pci_count; i++) {
        if (ho_tables.pci[i].disposition == RDHO_RELEASED || ho_tables.pci[i].disposition == RDHO_CANDIDATE)
            offer->eligible |= (u16)(1U << i);
    }
#ifdef RDCU_TEST_HO19
    if (ho_tables.settings.count > RDHO_SETTING_MAX)
        return RDCU_TR_IDLE;
    handover_log(offer);
#endif
    ho_lost();
    ho_tables.signature = RDHO_TABLES_SIGNATURE;
    ho_tables.size = RDHO_TABLES_SIZE;
    ho_tables.version = RDHO_VERSION;
    ho_tables.generation = offer->header.generation;
    offer->header.reserved1 = 0;
    kept_offer = offer;
    offer->tables_phys = rdcu_os_phys(&ho_tables);
    offer->tables_bytes = RDHO_TABLES_SIZE;
    return RDCU_TR_HO_CLASSIFIED;
}

/* The same after the stop where Windows gets no offer, for want of memory: nothing was
   captured before it, and the result still holds the session before or the shell's marks. */
static u32 decline_offer(RDHO_BLOCK *offer)
{
    unsigned i;

    offer->result.terminal = 0;
    if (!snapshot_pci(offer)) offer->header.pci_count = 0;
    for (i = 0; i < offer->header.pci_count; i++)
        ho_tables.pci[i].disposition = handover_disposition(&ho_tables.pci[i], offer->header.switches & RDHO_SW_WIN);
    notice_begin(offer);
    notice.memory = memory_short != 0;
    memory_short = 0;
    return RDCU_TR_IDLE;
}

/* The controllers DOS let go run again, one at least. */
static int all_restarted(void)
{
    unsigned i, k, n = 0;

    for (i = 0; i < notice.rows; i++) {
        if (ho_tables.pci[i].disposition != RDHO_RELEASED) continue;
        for (k = 0; k < rdcu_hcc_n; k++)
            if (rdcu_hcc[k].bdf == ho_tables.pci[i].bdf && !rdcu_hcc[k].vacant && !rdcu_hcc[k].retired) break;
        if (k == rdcu_hcc_n || rdcu_hcc[k].state != HCC_STARTED) return 0;
        n++;
    }
    return n != 0;
}

/* arg: bit 0 USB stays off; the character asked for in bits 8 and up, from 1. With 0 the words
   are chosen anew and logged, and the answer says whether there are any: the resident part
   writes them later, at an idle point of DOS. */
u32 rdcu_ho_notice(u32 arg)
{
    if ((arg >> 8) == 0) {
        if (notice.text != NULL && *notice.text)
            notice.unsaid = notice.start;
        notice.text = NULL;
        if (arg & 1) {
            notice.text = notice_off;
        } else if (windows_had_no_usb() && notice.only) {
            notice.text = notice.memory ? notice_memory_only :
                          windows_never_started_us() ? notice_never_only : notice_win30_only;
        } else if (windows_had_no_usb()) {
            if (!notice.waiting) notice.since = rdcu_ms();
            notice.waiting = 1;
            if (rdcu_usb_restarting() && rdcu_ms() - notice.since < NOTICE_START_MS)
                return RDCU_TR_HO_WAIT;
            if (!rdcu_usb_restarting() && all_restarted())
                notice.text = notice.memory ? notice_memory :
                              windows_never_started_us() ? notice_never : notice_win30;
        } else {
            notice.text = notice.unsaid;        /* a session with nothing of its own to say */
        }
        notice.unsaid = NULL;
        notice.start = notice.text;
        notice.win30 = notice.memory = notice.offered = notice.waiting = 0;
        if (notice.text == NULL)
            return 0;
        rdcu_log("dos: a notice is shown after Windows:\n");
        rdcu_log(notice.text);
        return 1;
    }
    if (notice.text == NULL || *notice.text == 0) return 0;
    return (u8)*notice.text++;
}

u32 rdcu_ho_declined(u32 linear)
{
    if (linear < RDHO_LOW || linear > RDHO_HIGH - RDHO_SIZE)
        return RDCU_TR_IDLE;
    return decline_offer((RDHO_BLOCK *)linear);
}

u32 rdcu_ho_classify(u32 linear)
{
    if (linear < RDHO_LOW || linear > RDHO_HIGH - RDHO_SIZE)
        return RDCU_TR_IDLE;
    return classify_offer((RDHO_BLOCK *)linear);
}

/* ---- the options and the flush (RDCU_FN_SETOPT, RDCU_FN_FLUSH; record 0007,
   section 13) ---- */

/* the log's level is rdc-usb-core's UsbDebugLevel, which its UsbLog reads at
   each line, and with it the block layer's debug lines (rdcublk.c's DBG, on at
   2 and above, as at loading: rdcustor.c's rdcu_blk_debug 1); the pointer
   speed is the byte /SPEED:n set (half the percentage, 0 for 100), which
   mouse_speed reads at each report. Each is written by one store, so a reader
   sees the value before or the value after, and no lock is taken. The lines
   below are the host's own (rdcu_log), written whatever the level. */
/* On the contract (record 0002, section 4.47.3): the level is this host's
   (rdcu_log_level, rdcuos.c), which its own lines (rdcu_logf), the class
   side's (rdc-usb-function-drivers' RdcuClUtLevel) and the block layer's read
   at once, and which the settings table gives the core as
   RdcUsbDebugLevel at each controller's next start (rdcusvc.c): the core's
   level is the one it latched at its start, as rdcuhost.h's settings are */
#define UsbDebugLevel rdcu_log_level

unsigned long rdcu_api_getopt(unsigned opt)
{
    if (opt == RDCU_OPT_DEBUG) return UsbDebugLevel;
    return rdcu_mspeed ? (u32)rdcu_mspeed * 2 : 100;
}

static void set_log_level(u32 level)
{
    UsbDebugLevel = level;
    RdcuClUtLevel = level;
    rdcu_blk_debug = level >= LOG_INFO;
}

void rdcu_init_log_level(u32 opts)
{
    const struct rdcu_ini_row *debug = rdcu_ini_key(RDCU_INI_DEBUGLEVEL_ID);

    set_log_level(opts & OPT_DEBUG ? 3 :
                  debug ? debug->value : RDCU_SET_DEBUG_LEVEL_DEFAULT);
}

void rdcu_api_setopt(unsigned opt, unsigned long v)
{
    if (opt == RDCU_OPT_DEBUG) {
        set_log_level(v);
        rdcu_log_set = 1;
        rdcu_log("dos: interface: the log's level set to ");
    } else {
        rdcu_mspeed = (u8)(v / 2);
        rdcu_log("dos: interface: the pointer speed set to ");
        v = rdcu_mspeed * 2UL;
    }
    rdcu_logu((u32)v);
    rdcu_log("\n");
}

/* every present disk's flush, each disk by its own ops as blk_flush_all goes
   over them (rdcustor.c's sd_flush, rdcufl.c's rdcu_slot_flush: 0 flushed, -2
   the disk gone, -1 an error or passed over at a stop's bound) */
void rdcu_api_flush(unsigned long *done, unsigned long *failed)
{
    int i, n = blk_count(), r;
    for (i = 0; i < n; i++) {
        struct blkdev *d = blk_get(i);
        if (d == NULL || !d->present || d->ops == NULL || d->ops->flush == NULL) continue;
        r = d->ops->flush(d);
        if (r == -2) continue;
        /* what may have been lost of it before is told here once, a failure now with it
           (record 0002, section 4.55) */
        if (blk_lost_flush(d->key, d->key2, d->sectors, d->ssize)) r = -1;
        if (r == 0) (*done)++;
        else (*failed)++;
    }
    *failed += rdcu_nvb_unsafe_gone();  /* a drive lost with data not safe is not left out of the answer */
    rdcu_log("dos: interface: flush: ");
    rdcu_logu((u32)*done);
    rdcu_log(" disk(s) flushed, ");
    rdcu_logu((u32)*failed);
    rdcu_log(" not\n");
}

unsigned long rdcu_api_log(char *out, unsigned long max)
{
    return rdcu_lgx_read(out, max);
}

unsigned short rdcu_api_logx(unsigned long mode, unsigned long epoch, unsigned long next, unsigned char *out,
                             unsigned long max, unsigned long *got)
{
    int r = rdcu_lgx_export(mode, epoch, next, out, max, got);
    return (unsigned short)(r == RDCU_LGX_OK ? RDCU_E_OK : r == RDCU_LGX_PARAM ? RDCU_E_NODEV : RDCU_E_IO);
}

/* ---- the mixer settings (RDCU_FN_AUD_VOLS; record 0035, section 5) ---- */

unsigned rdcu_api_vols(struct rdcu_volrec *out, unsigned max)
{
    if (out == NULL) return (unsigned)rdcu_ini_count();
    return (unsigned)rdcu_ini_get(out, (int)max);
}

#ifdef RDCU_DOS_AUDIO
static void audio_restore_present(void);
/* A request served on the worker, where the class may be called (not the
   timer's direct answer while no worker runs). */
static int api_on_worker;
#endif

unsigned short rdcu_api_volset(const struct rdcu_volrec *in, unsigned n)
{
    rdcu_ini_set(in, (int)n);
    rdcu_log("dos: mixer: ");
    rdcu_logu(n);
    rdcu_log(" settings record(s) set\n");
#ifdef RDCU_DOS_AUDIO
    if (api_on_worker) audio_restore_present();
#endif
    return RDCU_E_OK;
}

unsigned long rdcu_api_volpath(char *out, unsigned long max)
{
    return rdcu_ini_path(out, max);
}

u32 rdcu_ser_bdf(const RDCU_HOST *host)
{
    return host->bdf;
}

#if RDCU_API_V09
u16 rdcu_ser_tree_id(const RDCU_HOST *host, const RDCU_DEV *dev)
{
    return dev_tree_id(host, dev);
}

static int legacy_status_overlap(const struct rdcu_apish *slot, const struct rdcu_apireq *r)
{
    u32 low = (u32)slot->stage_seg << 4;
    u32 first = (r->buf >> 16) * 16 + (r->buf & 0xFFFFUL);

    /* Protect staging and any following CODE and status ranges. Compare the
       length against a distance so a large buflen cannot wrap. */
    return slot->stage_seg && slot->shell_hi > low && r->buf && r->buflen &&
           first < slot->shell_hi && (first >= low || r->buflen > low - first);
}

static enum rdcu_api_address_class usb_address(void *ctx, unsigned long first, unsigned long end)
{
    const struct rdcu_apish *slot = ctx;
    const volatile u16 *base_kb = plat_rm(0x413);
    u32 ceiling = (u32)*base_kb << 10;
    u32 stage = (u32)slot->stage_seg << 4;

    if (stage && first < stage + RDCU_SERXFER_STAGE_BYTES && stage < end) {
        const struct rdcu_apireq *r = (const struct rdcu_apireq *)slot->req.lin;
        u32 far_stage = (u32)slot->stage_seg << 16;

        u32 ports_bytes = RDCU_SERPORT_BYTES * RDCU_SERXFER_SLOTS;

        if (r->fn == RDCU_FN_SER_PORTS && slot->caller == far_stage &&
            r->buf == (far_stage | RDCU_SERXFER_STAGE_RESULT) && r->buflen == ports_bytes &&
            ((first == stage && end == stage + RDCU_REQ_BYTES) ||
             (first == stage + RDCU_SERXFER_STAGE_RESULT && end == first + ports_bytes)))
            return RDCU_API_ADDRESS_UMB;
        return RDCU_API_ADDRESS_EXCLUDED;
    }

    /* An upper mapping proves neither an allocated UMB nor a stable EMS bank.
       Until DOS supplies a proven arena and exclusion map, the shell and image
       admit only conventional memory. */
    if (end > ceiling || end > 0xA0000UL || slot->shell_lo >= slot->shell_hi ||
        (first < slot->shell_hi && slot->shell_lo < end))
        return RDCU_API_ADDRESS_EXCLUDED;
    return RDCU_API_ADDRESS_CONVENTIONAL;
}
#endif

#ifdef RDCU_DOS_AUDIO
#include "rdcuauen.h"

static int aud_engine_call(unsigned fn)
{
    return (fn >= RDCU_FN_AUD_DEVS && fn <= RDCU_FN_AUD_MIDI) || fn == RDCU_FN_AUD_MIDIIN;
}

/* The engine's public stream numbers run from 1 through MAXSTREAM (32). */
static struct aud_ring_slot {
    u32 addr, block, size;
    u16 owner, handle;
    u8 dev, gone, running, warned;
    u16 frame;
} aud_rings[32], aud_pending;

static u32 aud_linear(u32 addr)
{
    return ((addr >> 16) << 4) + (addr & 0xFFFF);
}

static const volatile u8 *aud_low(u32 linear)
{
    return plat_rm(((linear & ~15UL) << 12) | (linear & 15));
}

static u32 aud_ceiling(void)
{
    const volatile u8 *kb = aud_low(0x413);
    u32 end = ((u32)kb[0] | (u32)kb[1] << 8) << 10;
    return end < 0xA0000UL ? end : 0xA0000UL;
}

static int aud_outside_ems(u32 first, u32 end)
{
    u32 ems = sh->aud_ems;
    return !ems || end <= ems || first >= ems + 0x10000UL;
}

static int aud_span(u32 addr, u32 size)
{
    u32 first = aud_linear(addr), end = first + size;
    return sh != NULL && addr && size <= 0x10000UL - (addr & 0xFFFF) &&
           first >= 0x500 && end <= 0x100000UL &&
           (end <= aud_ceiling() || (sh->aud_umb && first >= sh->aud_umb)) &&
           aud_outside_ems(first, end) &&
           sh->shell_lo < sh->shell_hi && (end <= sh->shell_lo || first >= sh->shell_hi);
}

/* Follow only linked MCBs (record 0035, section 3). A stale header left
   inside a coalesced block cannot prove ownership. The one block below the
   upper chain that may end above conventional memory is the edge the shell
   proved at the open, whose end is the upper chain's first MCB. */
static u32 aud_block(u32 first, u32 size, u16 *owner, u32 *limit)
{
    u32 lol = aud_linear(sh->lol), at, end, top, ceiling = aud_ceiling();
    u32 umb = sh->aud_umb;
    const volatile u8 *m;
    u8 sig;
    int upper;

    if (lol < 0x502 || lol > ceiling) return 0;
    m = aud_low(lol - 2);
    at = ((u32)m[0] | (u32)m[1] << 8) << 4;
    while (at >= 0x500 && aud_outside_ems(at, at + 16)) {
        upper = umb && at >= umb;
        top = upper ? 0x100000UL : ceiling;
        if (at + 16 > top) break;
        m = aud_low(at);
        sig = m[0];
        if (sig != 'M' && sig != 'Z') break;
        end = at + 16 + (((u32)m[3] | (u32)m[4] << 8) << 4);
        if (first < at + 16) break;
        if (end <= top && first + size <= end) {
            *owner = (u16)(m[1] | (u16)m[2] << 8);
            *limit = end;
            return at;
        }
        if (!upper && umb && end == umb) {
            at = end;
            continue;
        }
        if (end > top || sig == 'Z') break;
        at = end;
    }
    return 0;
}

static struct winring *aud_ring_open(u32 addr, struct aud_ring_slot *slot)
{
    struct winring *r;
    u32 first = aud_linear(addr), request, limit, size, block;
    u16 owner, caller;
    unsigned i;

    if (!aud_span(addr, RDCU_RING_BYTES) || !aud_span(sh->caller, RDCU_REQ_BYTES))
        return NULL;
    block = aud_block(first, RDCU_RING_BYTES, &owner, &limit);
    if (!block || owner <= 8) return NULL;
    request = aud_linear(sh->caller);
    {
        u32 request_end;
        if (!aud_block(request, RDCU_REQ_BYTES, &caller, &request_end) || caller != owner)
            return NULL;
    }
    r = plat_rm(addr);
    if (r->magic != RDCU_RING_MAGIC || !r->size || r->size > limit - first - RDCU_RING_BYTES)
        return NULL;
    size = RDCU_RING_BYTES + r->size;
    if (!aud_span(addr, size) ||
        (first < request + RDCU_REQ_BYTES && request < first + size)) return NULL;
    for (i = 0; i < sizeof(aud_rings) / sizeof(aud_rings[0]); i++) {
        const struct aud_ring_slot *other = &aud_rings[i];
        u32 other_first = aud_linear(other->addr);
        if (other->addr && first < other_first + RDCU_RING_BYTES + other->size &&
            other_first < first + size) return NULL;
    }
    slot->addr = addr;
    slot->block = block;
    slot->size = r->size;
    slot->owner = owner;
    return r;
}

static int aud_cursors(const struct winring *r, u32 size, unsigned frame)
{
    u32 rd = r->rd, wr = r->wr;

    /* Hold the client's cursors to physical frame boundaries. The backlog
       is an unsigned difference, so the bound holds across the 32-bit wrap. */
    if (!frame || size % frame != 0 ||
        (rd % size) % frame != 0 || (wr % size) % frame != 0 ||
        wr - rd > size) return 0;
    /* Record 0035, section 3: for a frame that does not divide 2^32, keep
       bulk-copy clients and the engine from disagreeing on ring offsets
       when a cursor wraps during a batch. */
    return !(frame & (frame - 1)) || wr <= 0xFFFFFFFFUL - size;
}

static struct winring *aud_ring_check(const struct aud_ring_slot *slot, int mark)
{
    struct winring *r;
    u32 first = aud_linear(slot->addr), limit;
    u16 owner;

    if (!aud_span(slot->addr, RDCU_RING_BYTES) ||
        !slot->block || aud_block(first, RDCU_RING_BYTES, &owner, &limit) != slot->block ||
        owner != slot->owner) return NULL;
    r = plat_rm(slot->addr);
    if (r->magic != RDCU_RING_MAGIC) return NULL;
    if (r->size == slot->size && r->size <= limit - first - RDCU_RING_BYTES &&
        aud_span(slot->addr, RDCU_RING_BYTES + slot->size) &&
        aud_cursors(r, slot->size, slot->frame)) return r;
    if (mark) r->flags |= RDCU_RF_GONE;
    return NULL;
}

static struct winring *aud_ring(u32 addr)
{
    unsigned i;

    if (addr && aud_pending.addr == addr) return aud_ring_check(&aud_pending, 0);
    for (i = 0; i < sizeof(aud_rings) / sizeof(aud_rings[0]); i++)
        if (addr && aud_rings[i].addr == addr && !aud_rings[i].gone)
            return aud_ring_check(&aud_rings[i], 0);
    return NULL;
}

static struct {
    u32 ticks, max_ticks, late, max_late;
} aud_pass;

static void aud_log_pass(const char *event)
{
    rdcu_logf(0, "dos: USB audio %s. Engine pass %lu ticks, maximum %lu ticks. "
              "Service lateness %lu ms, maximum %lu ms.\n",
              event, aud_pass.ticks, aud_pass.max_ticks, aud_pass.late, aud_pass.max_late);
}

void rdcu_audio_report(u32 ticks, u32 max_ticks, u32 late, u32 max_late,
                       u32 budget_ticks, u32 budget_ms)
{
    unsigned i;
    u8 causes = (ticks > budget_ticks ? 1 : 0) | (late > budget_ms ? 2 : 0);

    aud_pass.ticks = ticks;
    aud_pass.max_ticks = max_ticks;
    aud_pass.late = late;
    aud_pass.max_late = max_late;
    if (!causes) return;
    /* The figures describe the shared pass. Each running stream reports
       each cause once over its lifetime, including across pause and reset. */
    for (i = 0; i < sizeof(aud_rings) / sizeof(aud_rings[0]); i++) {
        struct aud_ring_slot *slot = &aud_rings[i];

        if (!slot->addr || slot->gone || !slot->running) continue;
        if (causes & ~slot->warned) {
            slot->warned |= causes;
            aud_log_pass("over budget");
        }
    }
}

static void aud_closed(unsigned i)
{
    aud_rings[i].addr = 0;
    aud_log_pass("closed");
}

static void aud_end(unsigned i, int gone)
{
    struct winring *r = aud_ring_check(&aud_rings[i], 1);
    if (gone && r) r->flags |= RDCU_RF_GONE;
    (void)aeng_ctl(i + 1, RDCU_AC_CLOSE, 0);
    aud_closed(i);
}

static void aud_reap(void)
{
    unsigned i;

    for (i = 0; i < sizeof(aud_rings) / sizeof(aud_rings[0]); i++) {
        struct aud_ring_slot *slot = &aud_rings[i];
        const struct adev *dev;
        struct winring *ring;

        if (!slot->addr) continue;
        dev = adev_get(slot->dev);
        ring = aud_ring_check(slot, 0);
        if (ring == NULL) {
            aud_end(i, 1);
        } else if (!dev || dev->gone) {
            ring->flags |= RDCU_RF_GONE;
            slot->gone = 1;
        }
    }
}

void rdcu_audio_quiesce(void)
{
    unsigned i;

    for (i = 0; i < sizeof(aud_rings) / sizeof(aud_rings[0]); i++)
        if (aud_rings[i].addr) aud_end(i, 1);
}

void (*rdcu_audio_open_idle)(int dev, int dir);

static unsigned short aud_serve(struct rdcu_apireq *r)
{
    unsigned short status;
    if (r->fn == RDCU_FN_AUD_OPEN) {
        void *ring;
        int dev = (int)(r->arg0 & 0xFF);
        int dir = (int)((r->arg0 >> 8) & 1);
        int idle;
        struct adev *a;
        aud_reap();
        a = adev_get(dev);
        aud_pending.frame = (u16)((r->arg2 & 0xFF) / 8 * ((r->arg2 >> 8) & 0xFF));
        ring = aud_ring_open(r->buf, &aud_pending);
        if (ring == NULL || !aud_cursors(ring, aud_pending.size, aud_pending.frame)) {
            aud_pending.addr = 0;
            return !a || a->gone ? RDCU_E_NODEV : RDCU_E_BADARG;
        }
        /* An additional client must keep the current stream's refusal latch. */
        idle = rdcu_audio_open_idle && a && !aeng_busy(a, dir);
        status = rdcu_api_call(r, ring);
        if (status == RDCU_E_OK) {
            struct aud_ring_slot *slot = &aud_rings[r->retlen - 1];
            /* Win16 callers hold a WORD. Keep the low five bits as the
               slot and change the upper bits whenever that slot is reused. */
            aud_pending.handle = slot->handle ?
                (u16)(((slot->handle - 1 + 32) & 0x7FFF) + 1) : (u16)r->retlen;
            aud_pending.dev = (u8)dev;
            aud_pending.gone = 0;
            aud_pending.running = 0;
            aud_pending.warned = 0;
            *slot = aud_pending;
            r->retlen = slot->handle;
            if (idle) rdcu_audio_open_idle(dev, dir);
        }
        aud_pending.addr = 0;
        return status;
    } else if (r->fn == RDCU_FN_AUD_CTL) {
        u32 handle = r->arg0;
        unsigned i = (unsigned)((handle - 1) & 31);

        aud_reap();
        if (!handle || !aud_rings[i].addr || handle != aud_rings[i].handle)
            return RDCU_E_BADARG;
        if (aud_rings[i].gone && r->arg1 == RDCU_AC_START) return RDCU_E_NODEV;
        r->arg0 = i + 1;
        status = rdcu_api_call(r, NULL);
        r->arg0 = handle;
        if (status == RDCU_E_OK) {
            if (r->arg1 == RDCU_AC_CLOSE) aud_closed(i);
            else if (r->arg1 == RDCU_AC_START) aud_rings[i].running = 1;
            else if (r->arg1 == RDCU_AC_PAUSE || r->arg1 == RDCU_AC_RESET)
                aud_rings[i].running = 0;
        }
        return status;
    } else if (r->buf && r->buflen &&
               (r->fn == RDCU_FN_AUD_DEVS || r->fn == RDCU_FN_AUD_MIDI ||
                (r->fn == RDCU_FN_AUD_MIDIIN && !r->arg1))) {
        if (!aud_span(r->buf, r->buflen) || aud_linear(r->buf) + r->buflen > aud_ceiling())
            return RDCU_E_BADARG;
    }
    return rdcu_api_call(r, r->buf ? plat_rm(r->buf) : NULL);
}

static u32 audio_key(const struct adev *a)
{
    unsigned n;
    for (n = 0; n + 1 < sizeof(a->name) && a->name[n]; n++) {}
    return rdcu_ini_crc(((u32)a->vid << 16) | a->pid, (const unsigned char *)a->name, n);
}

void rdcu_audio_restore(int number)
{
    const struct adev *a = adev_get(number);
    struct rdcu_volrec rec;
    u32 value;
    unsigned n;
    int before;

    if (!a || !rdcu_ini_find(audio_key(a), &rec)) return;
    before = a->mute != 0;
    for (n = 0; n < RDCU_MX_COUNT; n++) (void)aeng_mix(number, n, 1, rec.vol[n], &value);
    (void)aeng_mix(number, RDCU_MX_MUTE, 1, rec.mute, &value);
    /* The device's own mute is written only where the record differs from
       what the engine held, the device's own at arrival: a record saved
       after another change leaves it, channel mutes included. */
    if ((rec.mute != 0) != before) rdcu_audio_mute(number, rec.mute != 0);
    (void)aeng_mix(number, RDCU_MX_SRC, 1, rec.insrc, &value);
}

/* WINUSB's api_vols: the records set become the settings of each present
   device they name, the hardware's as well (aeng.c, vrec_apply). */
static void audio_restore_present(void)
{
    int i;
    for (i = 0; i < MAXADEV; i++) {
        const struct adev *a = adev_get(i);
        if (a != NULL && !a->gone) rdcu_audio_restore(i);
    }
}

void rdcu_audio_forget(int number)
{
    unsigned i;

    for (i = 0; i < sizeof(aud_rings) / sizeof(aud_rings[0]); i++)
        if (aud_rings[i].addr && aud_rings[i].dev == number) aud_rings[i].gone = 1;
    aud_reap();
}

void rdcu_api_audsave(unsigned long dev)
{
    const struct adev *a = adev_get((int)dev);
    struct rdcu_volrec rec;
    unsigned n;
    if (a == NULL) return;
    rec.key = audio_key(a);
    for (n = 0; n < RDCU_MX_COUNT; n++) rec.vol[n] = a->vol[n];
    rec.insrc = a->insrc;
    rec.mute = a->mute;
    rec.rsv[0] = rec.rsv[1] = 0;
    rdcu_ini_store(&rec);
}

/* Record 0035, section 14.7: the bridge's host side. */
#define WCB_BYTES       2304UL
#define WCB_OPTS        20
#define WCB_BRIDGE      2272
#define WCB_PEER        (WCB_BRIDGE + 4)
#define WCB_STATE       (WCB_BRIDGE + 26)
#define WCB_OUTS        (WCB_BRIDGE + 27)
#define WCB_BEAT        (WCB_BRIDGE + 28)
typedef char wcb_peer_offset[offsetof(struct winbridge, peer) == WCB_PEER - WCB_BRIDGE ? 1 : -1];
typedef char wcb_state_offset[offsetof(struct winbridge, state) == WCB_STATE - WCB_BRIDGE ? 1 : -1];
typedef char wcb_outs_offset[offsetof(struct winbridge, outs) == WCB_OUTS - WCB_BRIDGE ? 1 : -1];
typedef char wcb_beat_offset[offsetof(struct winbridge, beat) == WCB_BEAT - WCB_BRIDGE ? 1 : -1];

static u8 wcb_said;

/* A linear address below the HMA's end as the real-mode address plat_rm maps. */
static volatile u8 *wcb_at(u32 linear)
{
    return (volatile u8 *)plat_rm(linear < 0xFFFF0UL ? ((linear & ~15UL) << 12) | (linear & 15)
                                                     : 0xFFFF0000UL | (linear - 0xFFFF0UL));
}

static volatile u8 *wcb_block(void)
{
    return sh != NULL && sh->wcb_st == 1 && sh->wcb_lin ? wcb_at(sh->wcb_lin) : NULL;
}

/* Inside conventional memory or the HMA, clear of the shell and of our own block. */
static int wcb_clear(u32 first, u32 size, u32 top)
{
    u32 own = sh->wcb_lin;
    return first >= 0x500 && size <= top - first && first + size <= top &&
           (first + size <= sh->shell_lo || first >= sh->shell_hi) &&
           (!own || first + size <= own || first >= own + WCB_BYTES);
}

static struct winbridge *wcb_peer(void)
{
    volatile u8 *b = wcb_block();
    u32 peer, first;

    if (b == NULL) return NULL;
    peer = (u32)b[WCB_PEER] | (u32)b[WCB_PEER + 1] << 8 |
           (u32)b[WCB_PEER + 2] << 16 | (u32)b[WCB_PEER + 3] << 24;
    if (!peer) return NULL;
    first = aud_linear(peer);
    if (!wcb_clear(first, WCB_BYTES, 0x10FFF0UL)) return NULL;
    return (struct winbridge *)(wcb_at(first) + WCB_BRIDGE);
}

/* Map the producer's ring, its data and the two MIDI queues that may follow. */
static struct winring *wcb_ring(struct winbridge *p, unsigned long *mapped)
{
    u32 top = aud_ceiling(), first = p->phys, want, have;

    *mapped = 0;
    if (!first || p->size > WINBR_PCM_MAX) return NULL;
    want = 32 + p->size + sizeof(struct winbrmidi) + sizeof(struct winbrmidiin);
    if (first >= 0x110000UL) {
        struct winring *ring;

        if (want > 0xFFFFFFFFUL - first) return NULL;
        /* The shell and bridge block are below the HMA's end. The locked XMS
           allocation contains the protected-mode image and both pools. */
        if (first < sh->xms_hi && first + want > sh->xms_lo) return NULL;
        ring = plat_mmio(first, want);
        if (!ring) return NULL;
        *mapped = want;
        return ring;
    }
    if (first >= top || 32 + p->size > top - first) return NULL;
    have = want < top - first ? want : top - first;
    if (!wcb_clear(first, have, top)) return NULL;
    *mapped = have;
    return (struct winring *)wcb_at(first);
}

/* Bytewise, outs last: a producer waits on outs and then reads the others. */
static void wcb_publish(struct winbridge *own)
{
    volatile u8 *b = wcb_block();
    unsigned i;

    if (b == NULL) return;
    for (i = 0; i < 4; i++) b[WCB_BEAT + i] = (u8)(own->beat >> (i * 8));
    b[WCB_STATE] = own->state;
    b[WCB_OUTS] = own->outs;
}

static void wcb_pass(void)
{
    volatile u8 *b;
    unsigned i;

    if (sh == NULL || wcb_said == sh->wcb_st) return;
    if (sh->wcb_st == 3) {
        rdcu_log("WINUSB-compatible answer not given: another program answers\n");
    } else if (sh->wcb_st == 2 && sh->wcb_lin) {
        b = wcb_at(sh->wcb_lin);
        b[WCB_OPTS] &= (u8)~1;
        b[WCB_STATE] = 0;
        b[WCB_OUTS] = 0;
        for (i = 0; i < 4; i++) b[WCB_BRIDGE + i] = b[WCB_PEER + i] = 0;
        rdcu_log("WINUSB-compatible answer withdrawn: another program now answers\n");
    }
    wcb_said = sh->wcb_st;
}
/* End of the bridge's host side. */

static u32 aud_ms(void) { return RdcuSvcClockMs(); }

void rdcu_audio_start(void)
{
    static const struct aehost host = {
        aud_ms, aud_ring, NULL, 400, 40, 120, 15, 0, RDCU_RING_MAGIC,
        wcb_peer, wcb_ring, wcb_publish
    };
    aeng_init(&host);
}

void rdcu_audio_poll(void)
{
    aud_reap();
    wcb_pass();
    aeng_poll();
}
void rdcu_audio_unbind(void);
void rdcu_audio_release(void);

void rdcu_audio_stop(void)
{
    rdcu_audio_quiesce();
    rdcu_audio_unbind();
    aeng_shutdown();
    rdcu_audio_release();
}
#endif

#if RDCU_API_V09
static void serve(int bounded)
#else
static void serve(void)
#endif
{
    struct rdcu_apireq *r = (struct rdcu_apireq *)sh->req.lin;
    calls++;
    if (r->fn == RDCU_FN_CDREQ) cdreqs++;
    /* The serial exchange and the unassigned serial range have no image entry. */
    if (r->fn >= RDCU_SER_RESERVED_KICK && r->fn <= 0x8F) {
        r->status = RDCU_E_BADFN;
        r->retlen = 0;
        sh->req.state = RDCU_RQ_DONE;
        return;
    }
#ifdef RDCU_DOS_AUDIO
    /* sound and MIDI left out (record 0055): not there, the mixer's saved settings with them */
    if ((rdcu_own & RDCU_SW_NOSND) && (aud_engine_call(r->fn) || r->fn == RDCU_FN_AUD_VOLS)) {
        r->retlen = 0;
        r->status = RDCU_E_NODEV;
        sh->req.state = RDCU_RQ_DONE;
        return;
    }
    if (aud_engine_call(r->fn)) {
        r->retlen = 0;
        r->status = aud_serve(r);
        sh->req.state = RDCU_RQ_DONE;
        return;
    }
#endif
    if ((r->fn >= RDCU_FN_USB_OPEN && r->fn <= RDCU_USB_RESERVED_LAST) ||
        (r->fn >= RDCU_FN_SER_PORTS && r->fn <= RDCU_FN_SER_RATE)) {
#if RDCU_API_V09
        struct rdcu_api_memory mem;
        mem.request = sh->caller;
        mem.classify = usb_address;
        mem.ctx = sh;
        mem.bounded = bounded;
        r->status = rdcu_api_call_at(r, r->buf ? plat_rm(r->buf) : NULL, &mem);
#else
        r->status = rdcu_api_call(r, NULL);
#endif
#if RDCU_API_V09
    } else if (legacy_status_overlap(sh, r)) {
        r->status = RDCU_E_BADARG;
        r->retlen = 0;
#endif
#ifdef RDCU_CAM_GLUE
    } else if (r->fn >= RDCU_FN_CAM_DEVS && r->fn <= RDCU_FN_CAM_FRAME &&
               !rdcu_on_work_stack()) {
        r->status = RDCU_E_NODEV;
        r->retlen = 0;
#endif
    } else {
        r->status = rdcu_api_call(r, r->buf ? plat_rm(r->buf) : NULL);
    }
    sh->req.state = RDCU_RQ_DONE;
}

#if RDCU_API_V09
int rdcu_api_large_refuse(void)
{
    struct rdcu_apireq *r;

    if (sh == NULL || sh->req.state != RDCU_RQ_NEW) return 0;
    r = (struct rdcu_apireq *)sh->req.lin;
    r->status = RDCU_E_BUSY;
    r->retlen = 5;
    sh->req.state = RDCU_RQ_DONE;
    return 1;
}
#endif

/* the timer entry, RDCU_TA_API: the shell's new request taken; answered here
   where no worker runs, else the worker woken for it */
void rdcu_api_take(int no_worker)
{
    if (sh == NULL || sh->req.state != RDCU_RQ_NEW) return;
    if (no_worker) {
        direct++;
#ifdef RDCU_DOS_AUDIO
        {
            struct rdcu_apireq *r = (struct rdcu_apireq *)sh->req.lin;
            if (aud_engine_call(r->fn)) {
                r->status = RDCU_E_NODEV;
                r->retlen = 0;
                sh->req.state = RDCU_RQ_DONE;
                return;
            }
        }
#endif
#if RDCU_API_V09
        serve(1);
#else
        serve();
#endif
        return;
    }
    sh->req.state = RDCU_RQ_TAKEN;
    rdcu_work_wake = 1;
}

/* the worker: a request taken, answered */
void rdcu_api_serve(void)
{
#ifdef RDCU_DOS_AUDIO
    api_on_worker = 1;
#endif
#if RDCU_API_V09
    if (sh != NULL && sh->req.state == RDCU_RQ_TAKEN) serve(0);
#else
    if (sh != NULL && sh->req.state == RDCU_RQ_TAKEN) serve();
#endif
#ifdef RDCU_DOS_AUDIO
    api_on_worker = 0;
#endif
}

/* the worker after each pass, and the timer entry where no worker runs: the
   answer the shell gives while the gate is closed */
void rdcu_api_keep(void)
{
    struct rdcu_info in;
    unsigned char *s = (unsigned char *)&in;
    u32 i;
    if (sh == NULL) return;
    for (i = 0; i < sizeof(in); i++) s[i] = 0;
    rdcu_api_info(&in);
    in.version = RDCU_API_VERSION;
    for (i = 0; i < sizeof(in); i++) sh->kept[i] = s[i];
}

void rdcu_api_figures(const char *when)
{
    if (sh == NULL) return;
    UsbLog(LOG_INFO, "dos: figures %s: interface: calls %u, of them RDCU_FN_CDREQ %u, answered without the worker %u\n",
           when, calls, cdreqs, direct);
}
