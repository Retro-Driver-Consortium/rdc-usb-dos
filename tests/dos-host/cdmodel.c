/* cdmodel.c - the CD link (src/common/rdcucdl.c) and the MSCDEX half
   (src/common/rdcucdx.c, WINUSB's cdrom.c arrived) with rdc-usb-function-drivers'
   CD core, against its fake MMC drive (tests/host/rdcucdtf.c, read from its
   checkout at the pin), under a fake storage core (design record 0011, section 11).

   Written new in rdc-usb-dos; test code, not a driver of this project. Built for
   the build host with Open Watcom 2 and run by scripts\build.ps1 -Target src and
   scripts/build.sh; a failure stops the build.

   The fake storage core is this file's: up to eight slots, each a fake drive with
   its identity, logical unit and medium generation, answering as rdcumsco.c
   answers for a CD slot: the sense of a failed command taken itself (REQUEST
   SENSE sent at once, the sense in the request with SRBST_AUTOSENSE_VALID),
   REQUEST SENSE and INQUIRY from the slot, a short READ(10) an error, a slot not
   present NOT READY, MEDIUM NOT PRESENT, a slot gone answering a selection
   timeout, and START STOP UNIT and PREVENT ALLOW MEDIUM REMOVAL as the drive
   answered them (rdc-usb-function-drivers' change for question 179: a refusal
   reported, not answered GOOD); each command can be made to take time on the
   clock, or to fail at the transport. Each request header is built as MSCDEX
   builds it and handed to cd_dos_request, its status word and its answer
   checked. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include "rdcuhost.h"
#include "rdcumssc.h"
#include "rdcucpu.h"

/* before rdcublk.h, whose macros name them */
void *rdcu_memcpy(void *d, const void *s, u32 n) { return memcpy(d, s, n); }
void *rdcu_memset(void *d, int c, u32 n) { return memset(d, c, n); }
int rdcu_memcmp(const void *a, const void *b, u32 n) { return memcmp(a, b, n); }

#include "rdcucdx.h"
#include "rdcucdl.h"
#include "rdcucdtf.h"

static unsigned checks, failures;
static char logbuf[32768];
static int loglen;

static void check(int ok, const char *what)
{
    checks++;
    if (!ok) {
        failures++;
        printf("cdmodel: FAIL %s\n", what);
    }
}

static void say_log(const char *fmt, va_list ap)
{
    if (loglen < (int)sizeof(logbuf) - 512) loglen += vsprintf(logbuf + loglen, fmt, ap);
}

/* ---- what the CD link calls on rdc-usb-core's host contract: the DOS host's
   names (src/dos/rdcuosn.h) and the slot layer's (rdcumssn.h, by its
   macros: OsTimeMs, UsbMemSet and UsbLog name the slot layer's) ---- */
static ULONG now = 1000;
ULONG OsTimeMs(void) { return now; }
void *rdcu_heap_alloc(u32 n) { return calloc(1, n); }
void rdcu_heap_free(void *p) { free(p); }
void UsbMemSet(void *d, int v, ULONG n) { memset(d, v, n); }
void rdcu_ev_init(void *e) { ((volatile u32 *)e)[0] = 0; }
void rdcu_ev_set(void *e) { ((volatile u32 *)e)[0] = 1; }
int rdcu_ev_wait(void *e, u32 ms) { (void)ms; return ((volatile u32 *)e)[0] != 0; }
int RdcuClUtFormat(char *b, int size, const char *fmt, ...)
{
    va_list ap;
    int n;
    va_start(ap, fmt);
    n = vsnprintf(b, (size_t)size, fmt, ap);
    va_end(ap);
    return n;
}
void UsbLog(ULONG level, const char *fmt, ...)
{
    va_list ap;
    (void)level;
    va_start(ap, fmt);
    say_log(fmt, ap);
    va_end(ap);
}

/* ---- what the block layer gives the half (rdcublk.h) ---- */
void kprintf(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    say_log(fmt, ap);
    va_end(ap);
}
static struct blkdev *regd[16];
static int nregd;
int blk_register(struct blkdev *d)
{
    int i;
    for (i = 0; i < nregd; i++)
        if (regd[i] == d) return i;
    regd[nregd] = d;
    return nregd++;
}
void blk_unregister(struct blkdev *d)
{
    int i;
    for (i = 0; i < nregd; i++)
        if (regd[i] == d) {
            regd[i] = regd[--nregd];
            return;
        }
}
static u8 cbuf[64];                         /* an IOCTL control block, "segment:offset" 1 */
static u8 *data;                            /* a READ LONG buffer, 2 */
void *plat_rm(u32 segoff) { return segoff == 1 ? (void *)cbuf : segoff == 2 ? (void *)data : NULL; }

/* ---- the fake storage core ---- */
ULONG UsbScsiSlotCount = 4;
static struct fslot {
    int present;
    UCHAR type;
    ULONG ident, lun, gen;
    FAKE_DRIVE f;
    UCHAR sense[18];
    int seltimeout;                         /* every command a selection timeout */
    ULONG delay;                            /* each command takes this long on the clock */
    int transport;                          /* this many commands fail at the transport, after delay */
    int shortread;                          /* READ(10) moves this many bytes fewer */
    UCHAR split_status;                     /* a cooked READ fails after its first part */
    ULONG pending_count;                    /* bytes in a request left in flight */
    int split_gone;                         /* the failure leaves the slot absent */
    int watched;                            /* the storage core's own watch of the medium is played */
    int ready;                              /* its unit's medium ready */
    ULONG moved, told;                      /* its medium's generation, and the one last told */
    int raw_sense;                          /* the next CHECK CONDITION gives this sense */
    UCHAR raw[18];
    unsigned execs;
} fs[SCSI_MAX_SLOTS];
static unsigned execs;

void UsbScsiGetSlot(int s, SCSI_SLOT_INFO *i)
{
    memset(i, 0, sizeof(*i));
    i->DevIndex = 0xFF;
    if (!fs[s].present) return;
    i->Present = 1;
    i->DeviceType = fs[s].type;
    memcpy(i->Inquiry + 8, "RDCTEST CD-ROM DRIVE    ", 24);
    i->Inquiry[0] = fs[s].type;
    i->DevIndex = (UCHAR)s;
    i->Lun = (UCHAR)fs[s].lun;
    i->Identity = fs[s].ident;
    i->MediaGen = fs[s].gen;
    i->MediaReady = (UCHAR)(fs[s].f.Medium != FAKE_NONE);
}

int UsbScsiSlotPresent(int s)
{
    return s >= 0 && s < SCSI_MAX_SLOTS && fs[s].present;
}

static void fail_check(SCSI_REQ *r, struct fslot *s, const UCHAR *sense)
{
    r->Transferred = 0;
    r->ScsiStatus = SCSIST_CHECK_CONDITION;
    memcpy(r->Sense, sense, 18);
    memcpy(s->sense, sense, 18);
    if (s->raw_sense) {
        memcpy(r->Sense, s->raw, 18);
        s->raw_sense = 0;
    }
    r->SenseLength = 18;
    r->SrbStatus = SRBST_ERROR | SRBST_AUTOSENSE_VALID;
}

/* The storage core's watch of a unit's medium (rdcumsco.c, UnitWatch, UnitTold and
   CompleteFromDevice): a command that needs the medium answered GOOD on a unit whose
   medium was not ready is a change, told by the answer to the next command, UNIT
   ATTENTION 28h, which the drive never sees. Played where a case asks for it. */
static int watch_answers(SCSI_REQ *r, struct fslot *s)
{
    UCHAR sense[18];
    if (!s->watched || s->moved == s->told || r->Cdb[0] == 0x03 || r->Cdb[0] == 0x12) return 0;
    memset(sense, 0, 18);
    sense[0] = 0x70; sense[2] = 0x06; sense[7] = 10; sense[12] = 0x28;
    s->told = s->moved;
    fail_check(r, s, sense);
    return 1;
}

static void watch_answered(SCSI_REQ *r, struct fslot *s)
{
    UCHAR op = r->Cdb[0];
    if (!s->watched) return;
    if (r->SrbStatus == SRBST_SUCCESS) {
        if (op != 0x00 && op != 0x25 && op != 0x28 && op != 0xA8) return;
        if (!s->ready) s->moved++;
        s->ready = 1;
    } else if (r->SrbStatus == (SRBST_ERROR | SRBST_AUTOSENSE_VALID)) {
        if ((r->Sense[2] & 15) == 0x02 && r->Sense[12] == 0x3A) {
            s->ready = 0;
            s->told = ++s->moved;
        } else if ((r->Sense[2] & 15) == 0x06 && r->Sense[12] == 0x28) {
            s->told = ++s->moved;
        }
    }
}

BOOLEAN UsbScsiExecute(SCSI_REQ *r)
{
    struct fslot *s = &fs[r->Target];
    UCHAR sense[18], op = r->Cdb[0];
    ULONG moved = 0, len;
    int k;
    execs++;
    s->execs++;
    now += s->delay;
    s->f.Now = now;
    r->Transferred = 0;
    if (s->pending_count) {
        r->Transferred = s->pending_count;
        return FALSE;
    }
    if (op == 0x28 && s->split_status && r->DataLength == 2 * RDCU_CD_SECTOR) {
        UCHAR first[12];
        /* Model the slot's completion for a split READ: only its first part is known moved. */
        memcpy(first, r->Cdb, sizeof(first));
        first[7] = 0;
        first[8] = 1;
        if (FakePacket(&s->f, first, r->Data, RDCU_CD_SECTOR, 0, sense, &moved) == 0)
            r->Transferred = moved;
        r->SrbStatus = s->split_status;
        r->ScsiStatus = s->split_status == SRBST_ERROR && !s->split_gone
                      ? SCSIST_CHECK_CONDITION : SCSIST_GOOD;
        if (s->split_gone) s->present = 0;
    } else if (s->seltimeout) {
        r->SrbStatus = SRBST_SELECTION_TIMEOUT;
        r->ScsiStatus = SCSIST_GOOD;
    } else if (!s->present) {
        memset(sense, 0, 18);
        sense[0] = 0x70; sense[2] = 0x02; sense[7] = 10; sense[12] = 0x3A;
        fail_check(r, s, sense);
    } else if (op == 0x03) {                /* REQUEST SENSE: from the slot */
        len = r->DataLength < 18 ? r->DataLength : 18;
        memcpy(r->Data, s->sense, len);
        memset(s->sense, 0, 18);
        r->Transferred = len;
        r->SrbStatus = SRBST_SUCCESS;
        r->ScsiStatus = SCSIST_GOOD;
    } else if (s->transport > 0) {
        s->transport--;
        r->SrbStatus = SRBST_ERROR;
        r->ScsiStatus = SCSIST_GOOD;
    } else if (!watch_answers(r, s)) {
        len = r->DataLength | (r->Direction == SCSI_DIR_OUT ? RDCU_CD_OUT : 0);
        memset(sense, 0, 18);
        k = FakePacket(&s->f, r->Cdb, r->DataLength ? r->Data : NULL, len, 0, sense, &moved);
        if (k == 1) {                       /* the storage core asks for the sense itself */
            UCHAR rs[12];
            ULONG m2 = 0;
            memset(rs, 0, sizeof(rs));
            rs[0] = 0x03;
            rs[4] = 18;
            k = FakePacket(&s->f, rs, sense, 18, 0, NULL, &m2) == 0 && m2 >= 3 ? 2 : 3;
        }
        if (k == 0) {
            r->Transferred = moved;
            if (op == 0x28 && s->shortread) r->Transferred = moved > (ULONG)s->shortread ? moved - s->shortread : 0;
            r->ScsiStatus = SCSIST_GOOD;
            /* the storage core's own read path: a short transfer is an error */
            r->SrbStatus = (UCHAR)((op == 0x28 || op == 0xA8) && r->Transferred < r->DataLength ? SRBST_ERROR
                                                                                               : SRBST_SUCCESS);
        } else if (k == 2) {
            fail_check(r, s, sense);
        } else if (k == 3) {                /* its REQUEST SENSE failed */
            r->ScsiStatus = SCSIST_CHECK_CONDITION;
            r->SrbStatus = SRBST_ERROR;
        } else {
            r->Transferred = moved;
            r->ScsiStatus = SCSIST_GOOD;
            r->SrbStatus = SRBST_ERROR;
        }
        watch_answered(r, s);
    }
    if (r->Complete) r->Complete(r);
    return TRUE;
}

/* ---- the slots ---- */
static ULONG gens = 1;

static void plug(int slot, ULONG ident, int medium)
{
    struct fslot *s = &fs[slot];
    memset(s, 0, sizeof(*s));
    s->present = 1;
    s->type = 5;
    s->ident = ident;
    s->gen = gens++;
    FakeReset(&s->f, medium);
    s->f.Now = now;
    rdcu_cd_watch();
}

static void unplug(int slot)
{
    fs[slot].present = 0;
    rdcu_cd_watch();
}

static RDCU_CD *drive(int unit)
{
    struct blkdev *b = cd_unit(unit);
    return b ? (RDCU_CD *)b->priv : NULL;
}

static int unit_of_slot(int slot)
{
    int u;
    for (u = 0; u < RDCU_CD_UNITS; u++)
        if (cd_unit(u) && cd_unit(u)->key == fs[slot].ident) return u;
    return -1;
}

/* ---- the request headers, as MSCDEX builds them ---- */
static u8 pkt[32];

static u16 status(void) { return (u16)(pkt[3] | (pkt[4] << 8)); }

static void head(int unit, int cmd, int len)
{
    memset(pkt, 0, sizeof(pkt));
    pkt[0] = (u8)len;
    pkt[1] = (u8)unit;
    pkt[2] = (u8)cmd;
}

static u16 ioctl(int unit, int out, int code, int arg)
{
    head(unit, out ? 12 : 3, 26);
    *(u32 *)(pkt + 14) = 1;
    memset(cbuf, 0xEE, sizeof(cbuf));
    cbuf[0] = (u8)code;
    cbuf[1] = (u8)arg;
    cd_dos_request(pkt);
    return status();
}

static u16 read_long(int unit, int mode, u32 start, u16 n, int raw)
{
    head(unit, 128, 27);
    pkt[13] = (u8)mode;
    *(u32 *)(pkt + 14) = 2;
    *(u16 *)(pkt + 18) = n;
    *(u32 *)(pkt + 20) = start;
    pkt[24] = (u8)raw;
    cd_dos_request(pkt);
    return status();
}

static u16 play(int unit, int mode, u32 start, u32 n)
{
    head(unit, 132, 22);
    pkt[13] = (u8)mode;
    *(u32 *)(pkt + 14) = start;
    *(u32 *)(pkt + 18) = n;
    cd_dos_request(pkt);
    return status();
}

static u16 simple(int unit, int cmd)
{
    head(unit, cmd, 13);
    cd_dos_request(pkt);
    return status();
}

static u32 le32(const u8 *p) { return p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24); }

#define DONE        0x0100
#define BUSY        0x0200
#define ERR(e)      (0x8100 | (e))

static unsigned count_log(const char *s)
{
    unsigned n = 0;
    const char *p = logbuf;
    while ((p = strstr(p, s)) != NULL) {
        n++;
        p++;
    }
    return n;
}

/* ---- the cases ---- */

static void packet_rows(void)
{
    RDCU_CD *cd;
    UCHAR c[12];
    int r;
    plug(0, 0x1111, FAKE_CDROM);
    cd = drive(0);
    check(cd != NULL && cd->media && cd->blocks == 30000, "packet: a data CD attached, its capacity read");
    memset(c, 0, sizeof(c));
    r = RdcuCdCmd(cd, c, NULL, 0, 5000);
    check(r == 0, "packet: GOOD, 0");
    fs[0].f.FailOp = 0x00; fs[0].f.FailCount = 1; fs[0].f.FailKey = 3; fs[0].f.FailAsc = 0x11;
    r = RdcuCdCmd(cd, c, NULL, 0, 5000);
    check(r == 1 && cd->key == 3 && cd->asc == 0x11, "packet: CHECK CONDITION with the sense, 2: the core has the sense");
    fs[0].f.Autosense = 1;
    fs[0].f.FailCount = 1;
    r = RdcuCdCmd(cd, c, NULL, 0, 5000);
    check(r == 1 && cd->key == 3, "packet: the drive's own autosense, the same");
    fs[0].f.Autosense = 0;
    /* record 0010, section 21.5, obligation 10: the forms of sense */
    {
        static const UCHAR descriptor[18] = { 0x72, 0x03, 0x11, 0x05 };
        static const UCHAR padded[18] = { 0x70, 0, 0x02, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x3A, 0x01 };
        static const UCHAR shortened[18] = { 0x70, 0, 0x02, 0, 0, 0, 0, 5, 0, 0, 0, 0, 0x3A, 0x01 };
        static const UCHAR unknown[18] = { 0x00, 0, 0x02, 0, 0, 0, 0, 10, 0, 0, 0, 0, 0x3A };
        fs[0].f.FailCount = 1;
        fs[0].raw_sense = 1;
        memcpy(fs[0].raw, descriptor, 18);
        r = RdcuCdCmd(cd, c, NULL, 0, 5000);
        check(r == 1 && cd->key == 3 && cd->asc == 0x11 && cd->ascq == 5, "sense: descriptor format taken apart");
        fs[0].f.FailCount = 1;
        fs[0].raw_sense = 1;
        memcpy(fs[0].raw, padded, 18);
        r = RdcuCdCmd(cd, c, NULL, 0, 5000);
        check(r == 1 && cd->key == 2 && cd->asc == 0 && cd->ascq == 0, "sense: padding past the additional length is absent");
        fs[0].f.FailCount = 1;
        fs[0].raw_sense = 1;
        memcpy(fs[0].raw, shortened, 18);
        r = RdcuCdCmd(cd, c, NULL, 0, 5000);
        check(r == 1 && cd->key == 2 && cd->asc == 0x3A && cd->ascq == 0, "sense: ASC within the length, ASCQ past it");
        fs[0].f.FailCount = 1;
        fs[0].raw_sense = 1;
        memcpy(fs[0].raw, unknown, 18);
        r = RdcuCdCmd(cd, c, NULL, 0, 5000);
        check(r == -1, "sense: an unknown response code is no sense");
    }
    /* record 0010, section 21.5, obligation 4: no block above 64 KB reaches the core */
    {
        UCHAR rd[12];
        u8 *big = (u8 *)malloc(3UL * 65536UL + 2);
        unsigned before;
        memset(rd, 0, sizeof(rd));
        rd[0] = 0x28;
        rd[8] = 1;
        before = execs;
        r = RdcuCdCmd(cd, rd, big, 65537UL, 5000);
        check(r == -1 && execs == before && cd->got == 0, "packet: a READ block above 64 KB refused before dispatch");
        rd[8] = 0;
        before = execs;
        r = RdcuCdCmd(cd, rd, big, 2048, 5000);
        check(r == -1 && execs == before, "packet: a READ of no blocks with data refused before dispatch");
        rd[8] = 3;
        before = execs;
        r = RdcuCdCmd(cd, rd, big, 3UL * 2048UL + 1, 5000);
        check(r == -1 && execs == before, "packet: a READ length not whole blocks refused before dispatch");
        rd[0] = 0xA8;
        rd[8] = 0;
        rd[9] = 3;
        before = execs;
        r = RdcuCdCmd(cd, rd, big, 3UL * 65536UL, 5000);
        check(execs == before + 1, "packet: a READ(12) of 64 KB blocks dispatched");
        free(big);
    }
    fs[0].f.FailCount = 1;
    fs[0].f.SenseFails = 1;
    execs = 0;
    r = RdcuCdCmd(cd, c, NULL, 0, 5000);
    check(r == -1 && execs == 1, "packet: CHECK CONDITION without the sense, -1, no REQUEST SENSE of the core");
    fs[0].transport = 1;
    r = RdcuCdCmd(cd, c, NULL, 0, 5000);
    check(r == -1, "packet: a transport failure, -1");
    fs[0].seltimeout = 1;
    r = RdcuCdCmd(cd, c, NULL, 0, 5000);
    check(r == 1 && cd->key == 2 && cd->asc == 0x3A, "packet: a selection timeout, 2 with NOT READY, MEDIUM NOT PRESENT");
    fs[0].seltimeout = 0;
    fs[0].shortread = 512;
    data = (u8 *)malloc(4096);
    r = RdcuCdReadSectors(cd, 10, 2, data, 0);
    check(r == -1 && cd->got == 4096 - 512, "packet: a short read, -1 with the bytes moved");
    fs[0].shortread = 0;
    free(data);
    data = NULL;
    fs[0].present = 0;
    r = RdcuCdCmd(cd, c, NULL, 0, 5000);
    check(r == 1 && cd->key == 2 && cd->asc == 0x3A, "packet: the slot no longer present, 2 with 02h/3Ah");
    rdcu_cd_watch();
    check(cd_unit(0) == NULL && cd_count() == 0, "packet: the slot gone, its drive ended by the watch");
}

static void partial_packet(void)
{
    RDCU_CD *cd;
    unsigned before;
    int r;
    plug(0, 0x1111, FAKE_CDROM);
    cd = drive(0);
    data = (u8 *)malloc(2 * RDCU_CD_SECTOR);
    memset(data, 0xEE, 2 * RDCU_CD_SECTOR);

    fs[0].pending_count = RDCU_CD_SECTOR;
    r = RdcuCdReadSectors(cd, 10, 2, data, 0);
    check(r == -1 && cd->got == 0, "split read: an event wait timeout reports zero");
    fs[0].pending_count = 0;

    fs[0].split_status = SRBST_ERROR;
    before = execs;
    r = RdcuCdReadSectors(cd, 10, 2, data, 0);
    check(r == -1 && execs == before + 1, "split read: missing sense fails without REQUEST SENSE");
    check(cd->got == RDCU_CD_SECTOR, "split read: missing sense keeps the moved count");
    check(data[5] == FakeByte(10, 5) && data[RDCU_CD_SECTOR] == 0xEE,
          "split read: only the completed part reached the buffer");

    r = read_long(0, 0, 10, 2, 0);
    check(r == ERR(11) && *(u16 *)(pkt + 18) == 0,
          "split read: READ LONG fails and counts only whole completed requests to the core");

    fs[0].split_status = SRBST_SELECTION_TIMEOUT;
    r = RdcuCdReadSectors(cd, 10, 2, data, 0);
    check(r == 1 && cd->key == 2 && cd->asc == 0x3A, "split read: status 0Ah maps to medium not present");
    check(cd->got == RDCU_CD_SECTOR, "split read: status 0Ah keeps the moved count");

    fs[0].split_status = SRBST_ERROR;
    fs[0].split_gone = 1;
    r = RdcuCdReadSectors(cd, 10, 2, data, 0);
    check(!fs[0].present && r == 1 && cd->key == 2 && cd->asc == 0x3A,
          "split read: a slot lost during dispatch maps to medium not present");
    check(cd->got == RDCU_CD_SECTOR, "split read: a lost slot keeps the moved count");

    before = execs;
    r = RdcuCdReadSectors(cd, 10, 2, data, 0);
    check(r == 1 && execs == before, "split read: a slot already absent is refused before dispatch");
    check(cd->got == 0, "split read: a refusal before dispatch reports zero");

    free(data);
    data = NULL;
    unplug(0);
}

static void inputs(void)
{
    u16 st;
    RDCU_CD *cd;
    unsigned e0;
    /* a unit with no drive: answered at once (R5) */
    execs = 0;
    st = ioctl(0, 0, 6, 0);
    check(st == DONE && le32(cbuf + 1) == (0x0001 | 0x0002 | 0x0004 | 0x0010 | 0x0800), "no drive: IOCTL 6, door open, no disc");
    st = ioctl(0, 0, 9, 0);
    check(st == DONE && cbuf[1] == 0xFF, "no drive: IOCTL 9, changed");
    st = read_long(0, 0, 16, 1, 0);
    check(st == ERR(2), "no drive: READ LONG, not ready");
    check(simple(0, 13) == DONE && simple(0, 14) == DONE, "no drive: open and close done");
    check(simple(8, 13) == ERR(1), "unit 8: unknown unit");
    check(execs == 0, "no drive: no command sent, no wait (R5)");

    plug(1, 0x2222, FAKE_CDROM);
    check(unit_of_slot(1) == 0, "a data CD: unit 0");
    st = ioctl(0, 0, 9, 0);
    check(st == DONE && cbuf[1] == 0xFF, "data CD: the first IOCTL 9 reports the change of a drive plugged in");
    st = ioctl(0, 0, 9, 0);
    check(st == DONE && cbuf[1] == 1, "data CD: the second, not changed");
    st = ioctl(0, 0, 6, 0);
    check(st == DONE && le32(cbuf + 1) == (0x0002 | 0x0004 | 0x0010 | 0x0200), "data CD: IOCTL 6, unlocked, raw, audio, Red Book, a disc");
    st = ioctl(0, 0, 8, 0);
    check(st == DONE && le32(cbuf + 1) == 30000, "data CD: IOCTL 8, 30,000 sectors");
    st = ioctl(0, 0, 7, 0);
    check(st == DONE && (cbuf[2] | (cbuf[3] << 8)) == 2048, "data CD: IOCTL 7 cooked, 2,048");
    st = ioctl(0, 0, 7, 1);
    check(st == DONE && (cbuf[2] | (cbuf[3] << 8)) == 2352, "data CD: IOCTL 7 raw, 2,352");
    st = ioctl(0, 0, 4, 0);
    check(st == DONE && cbuf[2] == 0xFF && cbuf[3] == 1, "data CD: IOCTL 4, WINUSB's fixed channels");
    st = ioctl(0, 0, 5, 0);
    check(st == DONE && cbuf[1] == 0, "data CD: IOCTL 5");
    st = ioctl(0, 0, 10, 0);
    check(st == DONE && cbuf[1] == 1 && cbuf[2] == 4 && le32(cbuf + 3) == ((6UL << 16) | (42UL << 8) | 0),
          "data CD: IOCTL 10, tracks 1 to 4, lead-out 06:42.00");
    check(fs[1].f.LastCdb[0] == 0x43 && fs[1].f.LastCdb[6] == 0xAA && fs[1].f.LastLen == 12,
          "data CD: IOCTL 10 is READ TOC from the lead-out, 12 bytes (R4)");
    st = ioctl(0, 0, 11, 2);
    check(st == DONE && le32(cbuf + 2) == ((1UL << 16) | (42UL << 8) | 0) && cbuf[6] == 0x41,
          "data CD: IOCTL 11 track 2, 01:42.00, a data track");
    check(fs[1].f.LastCdb[6] == 2 && fs[1].f.LastLen == 20, "data CD: IOCTL 11 is READ TOC from the track, 20 bytes (R4)");
    st = ioctl(0, 0, 11, 9);
    check(st == ERR(8), "data CD: IOCTL 11 of a track it does not have, sector not found");
    st = ioctl(0, 0, 11, 0);
    check(st == ERR(8), "data CD: IOCTL 11 of track 0, sector not found");
    e0 = fs[1].execs;
    st = ioctl(0, 0, 11, 100);
    check(st == ERR(8) && fs[1].execs == e0, "data CD: IOCTL 11 of track 100, sector not found, nothing sent (question 211)");
    st = ioctl(0, 0, 11, 9);
    fs[1].transport = 1;
    st = ioctl(0, 0, 11, 1);
    check(st == ERR(2), "data CD: IOCTL 11 failing at the transport after a refused track: not ready, no older sense read");
    st = ioctl(0, 0, 1, 0);
    check(st == DONE && le32(cbuf + 2) == 0, "data CD: IOCTL 1, the head at 0");
    st = ioctl(0, 0, 12, 0);
    check(st == DONE && cbuf[2] == 1, "data CD: IOCTL 12, the Q-channel's track");
    st = ioctl(0, 0, 14, 0);
    check(st == ERR(8), "data CD: IOCTL 14, no catalog number: sector not found");
    st = ioctl(0, 0, 15, 0);
    check(st == DONE && cbuf[1] == 0, "data CD: IOCTL 15, not paused");
    st = ioctl(0, 0, 13, 0);
    check(st == ERR(3), "data CD: IOCTL 13, unknown command");

    /* the tray opened */
    fs[1].f.TrayOpen = 1;
    fs[1].f.Medium = FAKE_NONE;
    now += 2000;
    st = ioctl(0, 0, 6, 0);
    check(st == DONE && (le32(cbuf + 1) & 0x0801) == 0x0801, "tray open: IOCTL 6, no disc, door open");
    st = ioctl(0, 0, 8, 0);
    check(st == ERR(2), "tray open: IOCTL 8, not ready");
    st = ioctl(0, 0, 10, 0);
    check(st == ERR(2), "tray open: IOCTL 10, not ready");
    st = ioctl(0, 0, 9, 0);
    check(st == DONE && cbuf[1] == 0xFF, "tray open: IOCTL 9, changed");

    /* a DVD */
    fs[1].f.TrayOpen = 0;
    FakeInsert(&fs[1].f, FAKE_DVD);
    now += 2000;
    st = ioctl(0, 0, 9, 0);
    check(st == DONE && cbuf[1] == 0xFF, "DVD: IOCTL 9, changed");
    st = ioctl(0, 0, 8, 0);
    check(st == DONE && le32(cbuf + 1) == 2000000, "DVD: IOCTL 8, 2,000,000 sectors");

    /* an audio CD with a catalog number */
    FakeInsert(&fs[1].f, FAKE_AUDIO);
    now += 2000;
    ioctl(0, 0, 9, 0);
    st = ioctl(0, 0, 14, 0);
    check(st == DONE && cbuf[2] == 0x01 && cbuf[3] == 0x23 && cbuf[8] == 0x20, "audio CD: IOCTL 14, the catalog number in BCD");
    st = ioctl(0, 0, 11, 1);
    check(st == DONE && cbuf[6] == 0x01, "audio CD: IOCTL 11, an audio track");
    cd = drive(0);
    e0 = fs[1].execs;
    st = ioctl(0, 0, 15, 0);
    check(st == DONE && fs[1].execs == e0, "audio CD: IOCTL 15 sends nothing");
    (void)cd;
    unplug(1);
}

static void outputs(void)
{
    u16 st;
    RDCU_CD *cd;
    UCHAR gen;
    plug(2, 0x3333, FAKE_CDROM);
    cd = drive(0);
    ioctl(0, 0, 9, 0);
    /* the lock */
    st = ioctl(0, 1, 1, 1);
    check(st == DONE && cd->locked && fs[2].f.Locked, "lock: done, locked");
    st = ioctl(0, 1, 0, 0);
    check(st == ERR(2) && fs[2].f.Count[0x1B] == 0, "eject while locked: not ready, nothing sent");
    st = ioctl(0, 1, 1, 0);
    check(st == DONE && !cd->locked, "unlock: done");
    fs[2].f.FailOp = 0x1E; fs[2].f.FailCount = 1; fs[2].f.FailKey = 5; fs[2].f.FailAsc = 0x24;
    st = ioctl(0, 1, 1, 1);
    check(st == ERR(0x0C) && !cd->locked, "lock refused: general failure, locked left clear");

    /* the drive's own lock, which the half does not know: the eject refused (R7) */
    fs[2].f.Locked = 1;
    st = ioctl(0, 1, 0, 0);
    check(st == ERR(2) && cd->media && !cd->changed && fs[2].f.Medium == FAKE_CDROM,
          "eject refused by the drive (05h/53h/02h): not ready, the front end's state as it was");
    fs[2].f.Locked = 0;
    fs[2].f.FailOp = 0x1B; fs[2].f.FailCount = 1; fs[2].f.FailKey = 2; fs[2].f.FailAsc = 0x04;
    st = ioctl(0, 1, 0, 0);
    check(st == ERR(2) && cd->media && !cd->changed, "eject failing NOT READY: not ready, state as it was");
    fs[2].f.FailCount = 1; fs[2].f.FailKey = 5; fs[2].f.FailAsc = 0x24;
    st = ioctl(0, 1, 0, 0);
    check(st == ERR(0x0C) && cd->media && !cd->changed, "eject failing ILLEGAL REQUEST: general failure, state as it was");
    fs[2].f.FailCount = 1; fs[2].f.FailKey = 3; fs[2].f.FailAsc = 0x11;
    st = ioctl(0, 1, 0, 0);
    check(st == ERR(0x0C) && cd->media, "eject failing MEDIUM ERROR: general failure");
    fs[2].transport = 1;
    st = ioctl(0, 1, 0, 0);
    check(st == ERR(0x0C) && cd->media && !cd->changed, "eject failing at the transport: general failure, state as it was");
    /* a unit attention: the core's own changes kept */
    gen = cd->gen;
    cd->paused = 1; cd->pstart = 10; cd->pend = 20;
    fs[2].f.Attention = 0x28;
    st = ioctl(0, 1, 0, 0);
    check(st == ERR(0x0F) && !cd->media && cd->changed && cd->gen == (UCHAR)(gen + 1) && !cd->paused && !cd->pend,
          "eject answered UNIT ATTENTION (28h): invalid disk change, the core's changes kept");
    st = ioctl(0, 0, 9, 0);
    check(st == DONE && cbuf[1] == 0xFF, "after it, IOCTL 9 reports the change");
    st = ioctl(0, 0, 9, 0);
    check(st == DONE && cbuf[1] == 1, "once");
    fs[2].f.Attention = 0x29;
    gen = cd->gen;
    st = ioctl(0, 1, 5, 0);
    check(st == ERR(0x0F) && cd->changed && cd->gen == (UCHAR)(gen + 1), "close tray answered UNIT ATTENTION (29h): invalid disk change");
    ioctl(0, 0, 9, 0);
    fs[2].f.FailOp = 0x1B; fs[2].f.FailCount = 1; fs[2].f.FailKey = 2; fs[2].f.FailAsc = 0x3A;
    st = ioctl(0, 1, 5, 0);
    check(st == ERR(2), "close tray failing NOT READY: not ready");
    /* success clears */
    now += 2000;
    RdcuCdReady(cd, 1);
    st = ioctl(0, 1, 0, 0);
    check(st == DONE && !cd->media && cd->changed && fs[2].f.TrayOpen && !cd_unit(0)->present,
          "eject done: the medium cleared, the change marked");
    st = ioctl(0, 1, 5, 0);
    check(st == DONE && !fs[2].f.TrayOpen, "close tray done");
    st = ioctl(0, 1, 2, 0);
    check(st == DONE, "reset drive done");
    st = ioctl(0, 1, 3, 0);
    check(st == DONE, "audio channel control accepted");
    st = ioctl(0, 1, 9, 0);
    check(st == ERR(3), "IOCTL output 9: unknown command");
    unplug(2);
}

static void reads(void)
{
    u16 st;
    u32 i, bad;
    unsigned c0;
    RDCU_CD *cd;
    plug(3, 0x4444, FAKE_CDROM);
    cd = drive(0);
    ioctl(0, 0, 9, 0);
    data = (u8 *)malloc(100 * 2352);
    c0 = fs[3].f.Count[0x28];
    st = read_long(0, 0, 100, 100, 0);
    for (i = 0, bad = 0; i < 100 * 2048; i++)
        if (data[i] != FakeByte(100 + i / 2048, i % 2048)) bad++;
    check(st == DONE && bad == 0, "READ LONG cooked, HSG, 100 sectors: the bytes");
    check(fs[3].f.Count[0x28] - c0 == 4, "READ LONG cooked: in pieces of 32 sectors, four commands (R2)");
    check(fs[3].f.LastBuf == data + 96 * 2048, "READ LONG: into the caller's buffer itself (R2)");
    check(cd_unit(0)->reads == 100 && CD_UNIT(cd)->head == 200, "READ LONG: the reads counted, the head after it");
    c0 = fs[3].f.Count[0xBE];
    st = read_long(0, 0, 50, 60, 1);
    for (i = 0, bad = 0; i < 60; i++)
        if (data[i * 2352 + 16] != FakeByte(50 + i, 0) || data[i * 2352 + 16 + 2047] != FakeByte(50 + i, 2047)) bad++;
    check(st == DONE && bad == 0, "READ LONG raw: 60 sectors of 2,352");
    check(fs[3].f.Count[0xBE] - c0 == 3, "READ LONG raw: in pieces of 27 sectors, three commands (R2)");
    st = read_long(0, 1, (0UL << 16) | (4UL << 8) | 10, 1, 0);      /* 00:04.10 = LBA 160 */
    check(st == DONE && data[0] == FakeByte(160, 0), "READ LONG, Red Book addressing");
    st = read_long(0, 0, 29999, 2, 0);
    check(st == ERR(8), "READ LONG past the medium: sector not found");
    st = read_long(0, 2, 0, 1, 0);
    check(st == ERR(3), "READ LONG, addressing mode 2: unknown command");
    fs[3].f.FailOp = 0x28; fs[3].f.FailCount = 1; fs[3].f.FailKey = 6; fs[3].f.FailAsc = 0x29;
    now += 2000;
    st = read_long(0, 0, 10, 1, 0);
    check(st == DONE, "READ LONG, a unit attention once: tried again, done");
    fs[3].f.FailCount = 2;
    now += 2000;
    st = read_long(0, 0, 10, 1, 0);
    check(st == ERR(0x0F) && *(u16 *)(pkt + 18) == 0, "READ LONG, a unit attention twice: invalid disk change, 0 read");
    now += 2000;
    ioctl(0, 0, 9, 0);
    fs[3].shortread = 2048;
    st = read_long(0, 0, 10, 40, 0);
    check(st == ERR(0x0B) && *(u16 *)(pkt + 18) == 0, "READ LONG, a short read: read fault, the count of sectors read");
    fs[3].shortread = 0;
    st = simple(0, 131);
    check(st == DONE, "SEEK done");
    head(0, 131, 24);
    *(u32 *)(pkt + 20) = 1234;
    cd_dos_request(pkt);
    check(status() == DONE && CD_UNIT(cd)->head == 1234, "SEEK: the head");
    check(simple(0, 8) == ERR(3) && simple(0, 134) == ERR(3), "the write commands refused");
    free(data);
    data = NULL;
    unplug(3);
}

static void audio(void)
{
    u16 st;
    RDCU_CD *cd;
    unsigned c0;
    plug(0, 0x5555, FAKE_AUDIO);
    cd = drive(0);
    ioctl(0, 0, 9, 0);
    c0 = fs[0].f.Count[0x47];
    st = play(0, 0, 1000, 0);
    check(st == DONE && fs[0].f.Count[0x47] == c0 && CD_UNIT(cd)->head == 1000, "PLAY of no sectors: a seek, nothing sent");
    st = play(0, 0, 1000, 500);
    check(st == (DONE | BUSY) && fs[0].f.Count[0x47] == c0 + 1 && cd->pstart == 1000 && cd->pend == 1500 && !cd->paused,
          "PLAY within the medium: done, busy; the play state set by the core (R3)");
    st = ioctl(0, 0, 6, 0);
    check(st == (DONE | BUSY) && (le32(cbuf + 1) & 0x0400), "playing: IOCTL 6 busy, playing");
    st = ioctl(0, 0, 15, 0);
    check(st == (DONE | BUSY) && cbuf[1] == 0 && le32(cbuf + 3) == RdcuCdLbaToMsf(1000) && le32(cbuf + 7) == RdcuCdLbaToMsf(1500),
          "playing: IOCTL 15, the range");
    st = simple(0, 133);
    check(st == DONE && cd->paused && fs[0].f.Audio == 0x12, "STOP AUDIO once: paused");
    st = ioctl(0, 0, 6, 0);
    check(st == DONE, "paused: not busy");
    st = ioctl(0, 0, 15, 0);
    check(st == DONE && cbuf[1] == 1, "paused: IOCTL 15 paused");
    st = simple(0, 136);
    check(st == (DONE | BUSY) && !cd->paused && fs[0].f.Audio == 0x11, "RESUME paused: playing");
    st = simple(0, 133);
    st = simple(0, 133);
    check(st == DONE && !cd->paused && !cd->pstart && !cd->pend && fs[0].f.Audio == 0x15, "STOP AUDIO twice: stopped, the state cleared");
    st = simple(0, 136);
    check(st == ERR(0x0C), "RESUME not paused: general failure");
    st = play(0, 0, 39000, 5000);
    check(st == (DONE | BUSY) && cd->pend == 40000, "PLAY past the medium: clipped to it");
    fs[0].f.Audio = 0x13;
    st = ioctl(0, 0, 1, 0);
    check(st == DONE, "a play completed: the busy bit clear");
    /* a disc replaced while paused (question 182) */
    st = play(0, 0, 2000, 100);
    simple(0, 133);
    check(cd->paused, "paused before the disc is replaced");
    FakeInsert(&fs[0].f, FAKE_AUDIO);
    st = ioctl(0, 0, 9, 0);
    check(st == DONE && cbuf[1] == 0xFF, "disc replaced: IOCTL 9 changed");
    st = ioctl(0, 0, 15, 0);
    check(st == DONE && cbuf[1] == 0 && le32(cbuf + 3) == RdcuCdLbaToMsf(0) && le32(cbuf + 7) == RdcuCdLbaToMsf(0),
          "disc replaced while paused: IOCTL 15, no pause, a range of 0 to 0");
    st = simple(0, 136);
    check(st == ERR(0x0C), "disc replaced while paused: RESUME refused, not paused");
    /* one removed while playing */
    st = play(0, 0, 2000, 100);
    fs[0].f.TrayOpen = 1;
    fs[0].f.Medium = FAKE_NONE;
    now += 2000;
    st = ioctl(0, 0, 6, 0);
    check(st == DONE && (le32(cbuf + 1) & 0x0800) && !cd->pend && !cd->paused, "disc removed while playing: no disc, the state cleared, not busy");
    unplug(0);
}

static void tracks40(void)
{
    u16 st;
    plug(1, 0x6666, FAKE_AUDIO);
    fs[1].f.Tracks = 40;
    ioctl(0, 0, 9, 0);
    st = ioctl(0, 0, 10, 0);
    check(st == DONE && cbuf[1] == 1 && cbuf[2] == 40, "40 tracks: IOCTL 10, tracks 1 to 40");
    st = ioctl(0, 0, 11, 35);
    check(st == DONE && le32(cbuf + 2) == RdcuCdLbaToMsf(34UL * 1000), "40 tracks: IOCTL 11, track 35 found (R4)");
    st = ioctl(0, 0, 11, 40);
    check(st == DONE && le32(cbuf + 2) == RdcuCdLbaToMsf(39UL * 1000), "40 tracks: track 40 found");
    st = ioctl(0, 0, 11, 41);
    check(st == ERR(8), "40 tracks: track 41 not found");
    unplug(1);
}

static void deadline(void)
{
    u16 st;
    RDCU_CD *cd;
    char before[64];
    plug(2, 0x7777, FAKE_CDROM);
    cd = drive(0);
    ioctl(0, 0, 9, 0);
    loglen = 0;
    logbuf[0] = 0;
    fs[2].delay = 6000;                     /* TEST UNIT READY asks for 5,000 ms */
    now += 2000;
    st = ioctl(0, 0, 8, 0);
    check(st == DONE && le32(cbuf + 1) == 30000, "a command answering after its ms: delivered as answered");
    check(count_log("command 00 took 6000 ms, past its 5000 ms") == 1, "the late command logged with its code and time");
    rdcu_cd_figures("now");
    sprintf(before, "past their deadline ");
    check(strstr(logbuf, "past their deadline 1 (longest 6000 ms, operation 00)") != NULL, "the late command counted");
    /* failing at the stage bounds: -1, a failure for RdcuCdReady, the third no medium */
    fs[2].transport = 3;
    now += 2000;
    st = ioctl(0, 0, 8, 0);
    check(st == DONE && cd->media, "a command failing at its bounds: the first tolerated");
    now += 2000;
    st = ioctl(0, 0, 8, 0);
    check(st == DONE && cd->media, "the second tolerated");
    now += 2000;
    st = ioctl(0, 0, 8, 0);
    check(st == ERR(2) && !cd->media, "the third in a row: no medium");
    fs[2].delay = 0;
    unplug(2);
}

static void identity(void)
{
    int u;
    /* R6: the same unit by identity, another drive the lowest free */
    plug(0, 0xA0, FAKE_CDROM);
    plug(1, 0xB0, FAKE_CDROM);
    check(unit_of_slot(0) == 0 && unit_of_slot(1) == 1 && cd_count() == 2, "two drives: units 0 and 1");
    unplug(0);
    check(cd_unit(0) == NULL && cd_count() == 2, "the first gone: unit 0 empty, the count still 2");
    plug(2, 0xA0, FAKE_CDROM);
    check(unit_of_slot(2) == 0, "the first back, in another slot: unit 0 again");
    unplug(1);
    unplug(2);
    check(cd_count() == 0, "both gone: count 0");
    plug(0, 0xB0, FAKE_CDROM);
    check(unit_of_slot(0) == 1, "the second back alone: unit 1, its own");
    check(ioctl(0, 0, 6, 0) == DONE && (le32(cbuf + 1) & 0x0800), "unit 0 empty meanwhile: no disc");
    unplug(0);
    /* a drive returning after another came and went in a different unit */
    plug(0, 0xA0, FAKE_CDROM);              /* unit 0 */
    plug(1, 0xB0, FAKE_CDROM);              /* unit 1 */
    unplug(1);                              /* unit 1 keeps B */
    unplug(0);                              /* unit 0 keeps A */
    plug(2, 0xC0, FAKE_CDROM);              /* C: lowest free, unit 0, A given up */
    check(unit_of_slot(2) == 0, "a third drive: the lowest free unit, 0");
    unplug(2);
    plug(3, 0xB0, FAKE_CDROM);
    check(unit_of_slot(3) == 1, "the second back after a third came and went in unit 0: unit 1 by its history");
    plug(0, 0xA0, FAKE_CDROM);
    check(unit_of_slot(0) == 0, "the first back, its history given up to the third: the lowest free, 0");
    unplug(3);
    unplug(0);
    /* every slot a drive: eight units */
    UsbScsiSlotCount = 8;
    for (u = 0; u < 8; u++) plug(u, 0xD00 + (ULONG)u, FAKE_CDROM);
    for (u = 0; u < 8 && cd_unit(u) != NULL; u++)
        ;
    check(u == 8 && cd_count() == 8, "eight slots of CD drives: eight units");
    check(count_log("beyond the 8 units") == 0, "no ninth drive with the storage core's eight slots");
    for (u = 0; u < 8; u++) unplug(u);
    UsbScsiSlotCount = 4;
    /* another device's attach in the same slot (another medium generation) ends the drive */
    plug(0, 0xE0, FAKE_CDROM);
    fs[0].gen = gens++;
    rdcu_cd_watch();
    check(unit_of_slot(0) >= 0 && count_log("(slot 0): the drive is gone") >= 1, "a new attach in the slot: the drive made again");
    unplug(0);
}

static void plugged_while_empty(void)
{
    u16 st;
    data = (u8 *)malloc(2048);
    st = read_long(0, 0, 16, 1, 0);
    check(st == ERR(2), "an empty unit: READ LONG not ready");
    plug(1, 0xF0, FAKE_CDROM);
    st = ioctl(0, 0, 6, 0);
    check(st == DONE && !(le32(cbuf + 1) & 0x0800), "plugged in: the first IOCTL 6 after the watch sees the disc");
    st = ioctl(0, 0, 9, 0);
    check(st == DONE && cbuf[1] == 0xFF, "plugged in: IOCTL 9 changed");
    st = read_long(0, 0, 16, 1, 0);
    check(st == DONE && data[5] == FakeByte(16, 5), "the READ LONG retried, as DOS's Retry does: served");
    free(data);
    data = NULL;
    unplug(1);
}

/* A disc put into a drive attached with none: the storage core tells the change of
   its own in answer to the command after the first TEST UNIT READY the drive
   answers GOOD, READ CAPACITY. The first access must serve the disc: MSCDEX sends
   its next request at once, within the half second a "no medium" answer is kept. */
static void disc_into_empty(void)
{
    static const struct { int code; const char *name; } first[3] = {
        { 9, "a disc into an empty drive: IOCTL 9, then READ LONG at once" },
        { 6, "a disc into an empty drive: IOCTL 6 sees it, then READ LONG at once" },
        { 0, "a disc into an empty drive: READ LONG as the first request" }
    };
    u16 st;
    int i, ok;
    unsigned before;
    data = (u8 *)malloc(2048);
    for (i = 0; i < 3; i++) {
        plug(0, 0xF10 + (ULONG)i, FAKE_NONE);
        fs[0].watched = 1;
        now += 2000;
        st = ioctl(0, 0, 9, 0);
        check(st == DONE && cbuf[1] == 0xFF, "an empty drive: IOCTL 9, changed since its attach");
        check(read_long(0, 0, 16, 1, 0) == ERR(2), "an empty drive: READ LONG not ready");
        before = execs;
        check(read_long(0, 0, 16, 1, 0) == ERR(2) && execs == before,
              "an empty drive: asked again at once, the same answer with no command");
        FakeInsert(&fs[0].f, FAKE_CDROM);
        now += 2000;
        ok = 1;
        if (first[i].code) {
            st = ioctl(0, 0, first[i].code, 0);
            ok = st == DONE && (first[i].code == 9 ? cbuf[1] == 0xFF : !(le32(cbuf + 1) & 0x0800));
        }
        memset(data, 0xEE, 2048);
        st = read_long(0, 0, 16, 1, 0);
        check(ok && st == DONE && data[5] == FakeByte(16, 5), first[i].name);
        if (first[i].code != 9) {
            st = ioctl(0, 0, 9, 0);
            check(st == DONE && cbuf[1] == 0xFF, "a disc into an empty drive: the change still told by IOCTL 9");
        }
        st = ioctl(0, 0, 9, 0);
        check(st == DONE && cbuf[1] == 1, "a disc into an empty drive: the change told once");
        unplug(0);
    }
    free(data);
    data = NULL;
}

int main(void)
{
    packet_rows();
    partial_packet();
    inputs();
    outputs();
    reads();
    audio();
    tracks40();
    deadline();
    identity();
    plugged_while_empty();
    disc_into_empty();
    printf("cdmodel: %u checks, %u failures\n", checks, failures);
    return failures ? 1 : 0;
}
