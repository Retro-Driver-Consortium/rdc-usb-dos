/* rdcucdl.c - the CD link: a CD logical unit that rdc-usb-function-drivers' storage
   core found, reaching that repository's CD and DVD command set (its
   src/basic/cdrom) and the MSCDEX half (rdcucdx.c) on this host.

   Written new in rdc-usb-dos (design record 0011, section 3; roadmap question 175):
   - the slots watched: after each pass of the worker, every slot of the storage
     core read; a slot present with the peripheral type 5 that has no drive gets
     one: a unit record with its 256 bytes, the unit chosen by the slot's identity
     (R6, question 178), the drive's state set by RdcuCdInit as a drive plugged in
     later, its block device registered with no letter (cd_register); a slot gone,
     of another identity or of another medium generation (another device's
     attach) ends its drive;
   - the packet function over the storage core's SCSI_REQ and UsbScsiExecute, its
     answer mapped as section 3's table gives it (question 42 (c));
   - the deadline (question 185, decided (a); rdcucdif.h as rdc-usb-function-drivers
     amended it): a command is not ended at its ms, the storage core's bounds on
     each stage of a command are the deadline, and every command ends by them; a
     command that took longer than its ms is delivered as the storage core
     answered it, logged with its operation code and its time, and counted;
   - the clock, OsTimeMs.

   The enhanced mode VxD (RDCU_POLL_CLASSES; record 0010, section 9) asks its disks'
   storage side which unit a drive has from DOS, and sends nothing more for a request
   its caller gave up.

   Shared by every host: it calls only the storage core and rdc-usb-core's
   services, never DOS. Every entry runs in work context: the watch between the
   worker's passes, the packet function inside the CD core's entries, which the
   worker calls one request at a time (record 0002, section 4.5), so that one
   caller at a time per drive holds by construction. */
/* on rdc-usb-core's host contract, built by rdc-usb-dos alone (its record 0002,
   section 4.47.3): the slot layer's contract form, and that host's names for the
   seam's event, wait and memory (its src/dos/rdcuosn.h) */
#include "rdcuhost.h"
#include "rdcumssc.h"
#include "rdcucpu.h"
#include "rdcuosn.h"
#include "rdcucdx.h"
#include "rdcucdl.h"
#ifdef RDCU_POLL_CLASSES
#include "rdcuvdsk.h"
#endif

#define CD_TYPE         5           /* the peripheral device type of a CD or DVD drive (SPC-4, INQUIRY) */
#define CD_UAS_MS       30000       /* the storage core's own bound on a UAS command (UAS_TIMEOUT_MS) */

struct cdlink {
    struct cdrom u;                 /* first: the unit record, whose first field is the CD core's drive */
    UCHAR small[256];               /* the CD core's 256 bytes: any memory, the storage core copies */
    SCSI_REQ req;
    OS_EVENT ev;
    int slot;
    ULONG ident, lun, gen;          /* the slot's identity, logical unit and medium generation at the attach */
    int unit;
    unsigned device;                /* the device's index at the attach, plus one; 0 not known */
};

static struct cdlink *drv[RDCU_CD_UNITS];
static struct {                     /* the last identity each unit served (R6) */
    ULONG ident, lun;
    UCHAR used;
} hist[RDCU_CD_UNITS];
static ULONG said[SCSI_MAX_SLOTS];  /* a slot's medium generation, plus one, once logged as given no unit */
static struct {
    ULONG attached, ended, refused, cmds, late, late_ms, late_op, failed;
} cst;

/* ---- the packet function and the clock ---- */

static void req_done(SCSI_REQ *r)
{
    OsEventSet(&((struct cdlink *)r->Context)->ev);
}

/* NOT READY, MEDIUM NOT PRESENT built here: the core takes the medium as gone at once */
static int not_present(UCHAR *sense)
{
    if (sense == NULL) return -1;
    UsbMemSet(sense, 0, 18);
    sense[0] = 0x70;
    sense[2] = 0x02;
    sense[7] = 10;
    sense[12] = 0x3A;
    return 2;
}

/* The sense of a failed command in fixed format, as the CD core reads it
   (design record 0010, section 21.5, obligation 10): descriptor format taken
   apart, and in fixed format only the bytes the sense length and the
   additional sense length cover, a field past them absent (0). 0: no usable
   sense. */
static int fixed_sense(const UCHAR *in, ULONG length, UCHAR *out)
{
    ULONG i, have = length < 18 ? length : 18;
    UCHAR code = have ? (UCHAR)(in[0] & 0x7F) : 0;
    UsbMemSet(out, 0, 18);
    if (code == 0x72 || code == 0x73) {
        if (have < 2) return 0;
        out[0] = 0x70;
        out[2] = (UCHAR)(in[1] & 0x0F);
        out[7] = 10;
        if (have > 2) out[12] = in[2];
        if (have > 3) out[13] = in[3];
        return 1;
    }
    if ((code != 0x70 && code != 0x71) || have < 3) return 0;
    if (have > 8 && 8UL + in[7] < have) have = 8UL + in[7];
    for (i = 0; i < have; i++) out[i] = in[i];
    return 1;
}

/* No READ or WRITE whose block, its data length over the CDB's block count,
   exceeds 64 KB reaches the storage core (design record 0010, section 21.5,
   obligation 4); the count and the length are checked before the division. */
static int block_fits(const UCHAR *cdb, ULONG n)
{
    ULONG count;
    switch (cdb[0]) {
    case 0x28: case 0x2A: case 0x2E:    /* READ, WRITE, WRITE AND VERIFY (10) */
        count = ((ULONG)cdb[7] << 8) | cdb[8];
        break;
    case 0xA8: case 0xAA: case 0xAE:    /* the same (12) */
        count = ((ULONG)cdb[6] << 24) | ((ULONG)cdb[7] << 16) | ((ULONG)cdb[8] << 8) | cdb[9];
        break;
    case 0xBE:                          /* READ CD */
        count = ((ULONG)cdb[6] << 16) | ((ULONG)cdb[7] << 8) | cdb[8];
        break;
    default:
        return 1;
    }
    if (count == 0) return n == 0;
    return n % count == 0 && n / count <= 65536UL;
}

static int cd_packet(void *priv, const UCHAR *cdb, void *buf, ULONG len, ULONG ms, UCHAR *sense, ULONG *done)
{
    struct cdlink *d = (struct cdlink *)priv;
    SCSI_REQ *r = &d->req;
    ULONG n = len & ~RDCU_CD_OUT, t0, dt, i;
    UCHAR st;
    int timed_out;
    *done = 0;
    if (!block_fits(cdb, n)) return -1;
#ifdef RDCU_POLL_CLASSES
    if (rdcu_vdisk_given_up()) return -1;
#endif
    if (!UsbScsiSlotPresent(d->slot)) return not_present(sense);
    UsbMemSet(r, 0, sizeof(*r));
    r->Target = (UCHAR)d->slot;
    r->CdbLength = 12;
    for (i = 0; i < 12; i++) r->Cdb[i] = cdb[i];
    r->Direction = (UCHAR)(n == 0 ? SCSI_DIR_NONE : (len & RDCU_CD_OUT) ? SCSI_DIR_OUT : SCSI_DIR_IN);
    r->Data = n ? buf : NULL;
    r->DataLength = n;
    r->Complete = req_done;
    r->Context = d;
    OsEventInit(&d->ev);
    cst.cmds++;
    t0 = OsTimeMs();
    /* completes later: UAS with streams only, which this host never starts */
    timed_out = !UsbScsiExecute(r) && !OsEventWait(&d->ev, CD_UAS_MS);
    if (timed_out) {
        cst.failed++;
        return -1;
    }
    /* On failure, a completed split READ may report only the parts that completed. */
    *done = r->Transferred;
    dt = OsTimeMs() - t0;
    if (dt > ms) {
        /* the deadline's exception (question 185): delivered as answered, logged, counted */
        cst.late++;
        if (dt > cst.late_ms) {
            cst.late_ms = dt;
            cst.late_op = cdb[0];
        }
        UsbLog(LOG_INFO, "cd: unit %d: command %02x took %u ms, past its %u ms; delivered as answered\n", d->unit,
               cdb[0], dt, ms);
    }
    st = (UCHAR)(r->SrbStatus & 0x3F);
    if (st == SRBST_SUCCESS && r->ScsiStatus == SCSIST_GOOD) return 0;
    cst.failed++;
    if (st == SRBST_SELECTION_TIMEOUT || st == SRBST_NO_DEVICE || !UsbScsiSlotPresent(d->slot))
        return not_present(sense);
    if (r->ScsiStatus == SCSIST_CHECK_CONDITION) {
        /* the storage core took the sense itself; without it, 1 would make the core send
           REQUEST SENSE, which the slot answers itself with NO SENSE */
        if (!(r->SrbStatus & SRBST_AUTOSENSE_VALID) || sense == NULL) return -1;
        return fixed_sense(r->Sense, r->SenseLength, sense) ? 2 : -1;
    }
    return -1;
}

static ULONG cd_clock(void *priv)
{
    (void)priv;
    return OsTimeMs();
}

/* ---- the slots watched ---- */

static void copy_text(char *out, const UCHAR *in, int n)
{
    int i, k = 0;
    for (i = 0; i < n; i++) out[k++] = (char)((in[i] >= 0x20 && in[i] < 0x7F) ? in[i] : ' ');
    while (k > 0 && out[k - 1] == ' ') k--;
    out[k] = 0;
}

/* R6: the unit this drive had, where it is free, else the lowest free unit; -1 none */
static int pick_unit(ULONG ident, ULONG lun)
{
    int u;
    for (u = 0; u < RDCU_CD_UNITS; u++)
        if (drv[u] == NULL && hist[u].used && hist[u].ident == ident && hist[u].lun == lun) return u;
    for (u = 0; u < RDCU_CD_UNITS; u++)
        if (drv[u] == NULL) return u;
    return -1;
}

static void end_drive(struct cdlink *d)
{
    UsbLog(LOG_INFO, "cd: unit %d (slot %d): the drive is gone\n", d->unit, d->slot);
    cd_unregister(&d->u.bd);
    drv[d->unit] = NULL;
    cst.ended++;
    OsFree(d);
}

static void attach(int slot, const SCSI_SLOT_INFO *si)
{
    struct cdlink *d;
    char v[9], m[17];
    int u;
#ifdef RDCU_POLL_CLASSES
    u = rdcu_vsto_cd_unit(slot, si->MediaGen, si->Identity, si->Lun);
    if (u == RDCU_CD_LATER) return;
    if (u < 0)
#endif
    u = pick_unit(si->Identity, si->Lun);
    if (u < 0) {
        if (said[slot] != si->MediaGen + 1) {
            UsbLog(LOG_INFO, "cd: slot %d: a CD or DVD drive beyond the %u units: not served\n", slot, RDCU_CD_UNITS);
            said[slot] = si->MediaGen + 1;
            cst.refused++;
        }
        return;
    }
    d = (struct cdlink *)OsAlloc(sizeof(*d));
    if (d == NULL) {
        if (said[slot] != si->MediaGen + 1) {
            UsbLog(LOG_INFO, "cd: slot %d: no memory for the drive\n", slot);
            said[slot] = si->MediaGen + 1;
        }
        return;
    }
    UsbMemSet(d, 0, sizeof(*d));
    d->slot = slot;
    d->ident = si->Identity;
    d->lun = si->Lun;
    d->gen = si->MediaGen;
    d->unit = u;
    d->device = si->DevIndex != 0xFF ? si->DevIndex + 1U : 0;
    d->u.bd.key = si->Identity;
    d->u.bd.key2 = si->Lun;
    copy_text(v, si->Inquiry + 8, 8);
    copy_text(m, si->Inquiry + 16, 16);
    UsbFormat(d->u.bd.model, sizeof(d->u.bd.model), "%s %s", v, m);
    drv[u] = d;
    RdcuCdInit(&d->u.c, cd_packet, cd_clock, d, d->small, 1);
    if (cd_register(&d->u, u) != u) {
        drv[u] = NULL;
        OsFree(d);
        return;
    }
    hist[u].ident = si->Identity;
    hist[u].lun = si->Lun;
    hist[u].used = 1;
    cst.attached++;
    UsbLog(LOG_INFO, "cd: slot %d is unit %d: %s, identity %08x, logical unit %u%s\n", slot, u, d->u.bd.model,
           si->Identity, si->Lun, d->u.c.media ? "" : ", no medium");
}

void rdcu_cd_watch(void)
{
    SCSI_SLOT_INFO si;
    ULONG i;
    int u;
    for (u = 0; u < RDCU_CD_UNITS; u++) {
        struct cdlink *d = drv[u];
        if (d == NULL) continue;
        UsbScsiGetSlot(d->slot, &si);
        if (!si.Present || si.DeviceType != CD_TYPE || si.Identity != d->ident || si.Lun != d->lun ||
            si.MediaGen != d->gen)
            end_drive(d);
    }
    for (i = 0; i < UsbScsiSlotCount && i < SCSI_MAX_SLOTS; i++) {
        UsbScsiGetSlot((int)i, &si);
        if (!si.Present || si.DeviceType != CD_TYPE) continue;
        for (u = 0; u < RDCU_CD_UNITS; u++)
            if (drv[u] != NULL && drv[u]->slot == (int)i) break;
        if (u == RDCU_CD_UNITS) attach((int)i, &si);
    }
}

unsigned rdcu_cd_device(int unit)
{
    return unit >= 0 && unit < RDCU_CD_UNITS && drv[unit] != NULL ? drv[unit]->device : 0;
}

void rdcu_cd_figures(const char *when)
{
    UsbLog(LOG_INFO, "dos: figures %s: CD: drives attached %u, ended %u, refused %u; commands %u, failed %u, "
           "past their deadline %u (longest %u ms, operation %02x)\n", when, cst.attached, cst.ended, cst.refused,
           cst.cmds, cst.failed, cst.late, cst.late_ms, cst.late_op);
}

void rdcu_cd_summary(void (*say)(const char *fmt, ...))
{
    int u;
    for (u = 0; u < RDCU_CD_UNITS; u++)
        if (drv[u] != NULL)
            say("RDCUDOS: CD unit %u: the USB drive %s%s\n", u, drv[u]->u.bd.model,
                drv[u]->u.c.media ? "" : ", no disc");
}
