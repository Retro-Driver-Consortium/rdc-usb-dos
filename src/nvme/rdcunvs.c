/* rdcunvs.c - RDCUCORE.BIN: the NVMe command core's sequences: a controller's
   attachment, its start (disable, the admin queue, enable, Identify, the I/O
   queue pair, the namespaces and their write protection), the transfers and
   the flush, the hang's window, the reset with its comparison of identity,
   and the stop's shutdown and disable (design record 0052, sections 3 and 8
   to 11; questions 1321 to 1324).

   Written new in rdc-usb-dos from the NVM Express Base Specification
   (revision 1.4: section 3.1, the controller registers; 4.3, the PRP entries
   and list; 5.15, Identify; 5.21.1.29, the namespace write protection
   feature; 6.8, 6.9 and 6.14, Flush, Read and Write; 7.6.1, the
   initialization; 7.6.2, the shutdown; revision 2.0 for CRTO and FLBAS's
   extended index). rdc-nvmewin's own sequences (NvmeStartController,
   NvmeInitializeController, NvmeReinitialize, NvmeCheckState,
   NvmeShutdownController, its namespace scan and its read and write build)
   are tied to its hot plug's setup stages, its SRBs and ScsiPort's calls;
   the range and dependency audit of scripts/arrival found them too coupled
   to take (question 1327 (a), its rule for such a function), so none of
   their lines is here. The register access, the submission, the completion
   walk and the commands that make the queues and read Identify data are
   rdcunvc.c's.

   Every wait goes through the host's stall, which parks the controller's
   work stack past the call's budget (D34; question 1322 (a)): this file's
   loops are written as plain waits and never run with interrupts off.

   Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng. */
#include "rdcunvh.h"

#define RDCUNV_START_ADMIN_MS   30000UL /* the admin commands after the enable (section 9) */
#define RDCUNV_LIST_MAX         32      /* NSIDs taken at a time from the active list or 1..NN */
#define RDCUNV_IDS_MAX          1024    /* NSIDs read in all (its start's bound holds besides) */
#define RDCUNV_BOUNCE_BYTES     0x10000UL
#define RDCUNV_VER_1_1          0x00010100UL

#define RD(c, o)        NvmeReadReg32((c), (o))
#define WR(c, o, v)     NvmeWriteReg32((c), (o), (v))
#define NOW(c)          ((c)->svc->ms((c)->host))
#define LOG(c, m)       ((c)->svc->log((c)->host, (m)))
#define LOG1(c, m, a)   ((c)->svc->log((c)->host, (m), (a)))
#define LOG2(c, m, a, b) ((c)->svc->log((c)->host, (m), (a), (b)))

static u32 lo32(u64 v) { return ((u32 *)&v)[0]; }
static u32 hi32(u64 v) { return ((u32 *)&v)[1]; }

u32 rdcunv_ctl_size(void)
{
    return sizeof(struct rdcunv_ctl);
}

/* the largest power of two not above n, n 2 to 16 */
static u32 pow2_floor(u32 n, u8 *bits)
{
    u32 v = 2;
    u8 b = 1;

    while (v * 2 <= n) {
        v *= 2;
        b++;
    }
    *bits = b;
    return v;
}

static void queue_init(PNVME_QUEUE q, USHORT id, void *sq, u32 sq_pa, void *cq, u32 cq_pa, u32 n, u8 bits)
{
    rdcunv_zero(q, sizeof(*q));
    q->SubmissionQueue = sq;
    q->CompletionQueue = cq;
    q->SubmissionQueuePhys.QuadPart = sq_pa;
    q->CompletionQueuePhys.QuadPart = cq_pa;
    q->QueueId = id;
    q->QueueSize = (USHORT)n;
    q->QueueSizeMask = (USHORT)(n - 1);
    q->QueueSizeBits = bits;
    q->CompletionQueueHead = n;
}

/* Read only: CAP, VS and CRTO; nothing is written to the controller here.
   A controller this driver cannot serve (section 3) is refused before its
   start, and a register window too small for the doorbells it uses
   (section 4: the I/O completion queue's head doorbell and its four bytes). */
int rdcunv_attach(struct rdcunv_ctl *c, const struct rdcunv_svc *svc, void *host, u32 barlen, const struct rdcunv_mem *m)
{
    u32 lo, hi, entries, n, to, need;
    u8 bits;

    rdcunv_zero(c, sizeof(*c));
    c->svc = svc;
    c->host = host;
    c->mem = *m;
    c->ControllerRegistersLength = barlen;
    c->IoQueuesAllocated = 1;
    if (barlen < 0x40) return RDCUNV_E_UNSUP;
    lo = RD(c, NVME_REG_CAP);
    hi = RD(c, NVME_REG_CAP + 4);
    if (lo == 0xFFFFFFFFUL && hi == 0xFFFFFFFFUL) {
        c->Gone = 1;
        return RDCUNV_E_GONE;
    }
    ((u32 *)&c->ControllerCapabilities)[0] = lo;
    ((u32 *)&c->ControllerCapabilities)[1] = hi;
    c->CapHi = hi;
    if (!(hi & NVME_CAPH_CSS_NVM)) {
        LOG(c, "nvme: no NVM command set in CAP.CSS; not served\n");
        return RDCUNV_E_UNSUP;
    }
    if ((hi >> NVME_CAPH_MPSMIN_SHIFT) & NVME_CAPH_MPSMIN_MASK) {
        LOG(c, "nvme: CAP.MPSMIN above 4 KB; not served\n");
        return RDCUNV_E_UNSUP;
    }
    c->DoorbellStride = 4UL << (hi & NVME_CAPH_DSTRD_MASK);
    need = NVME_REG_DBS + 3 * c->DoorbellStride + 4;
    if (barlen < need) {
        LOG2(c, "nvme: register window %u bytes, the doorbells need %u; not served\n", barlen, need);
        return RDCUNV_E_UNSUP;
    }
    entries = (lo & NVME_CAP_MQES_MASK) + 1;    /* MQES is zero-based; 0 is not a legal value */
    if (entries < 2) {
        LOG(c, "nvme: CAP.MQES 0; not served\n");
        return RDCUNV_E_UNSUP;
    }
    /* a power of two: the walk's phase is the head counter's bit QueueSizeBits */
    n = pow2_floor(entries < 16 ? entries : 16, &bits);
    c->MaxQueueEntries = (USHORT)n;
    to = (lo >> NVME_CAP_TO_SHIFT) & 0xFF;
    c->ReadyMs = to ? to * 500UL : 500UL;
    c->EnableMs = c->ReadyMs;
    if (hi & NVME_CAPH_CRWMS) {
        u32 crwmt = RD(c, NVME_REG_CRTO) & NVME_CRTO_CRWMT_MASK;
        if (crwmt) c->EnableMs = crwmt * 500UL;
    }
    c->Version = RD(c, NVME_REG_VS);
    queue_init(&c->AdminQueue, 0, m->asq, m->asq_pa, m->acq, m->acq_pa, n, bits);
    queue_init(&c->IoQueue, 1, m->iosq, m->iosq_pa, m->iocq, m->iocq_pa, n, bits);
    return RDCUNV_OK;
}

/* CSTS.RDY waited for to read want, within limit_ms */
static u32 stop_share(struct rdcunv_ctl *c);

static int wait_rdy(struct rdcunv_ctl *c, int want, u32 limit_ms)
{
    u32 t0 = NOW(c), csts, seq = c->StopSeq, t1 = t0, share = limit_ms;

    for (;;) {
        csts = RD(c, NVME_REG_CSTS);
        if (csts == 0xFFFFFFFFUL) {
            c->Gone = 1;
            return RDCUNV_E_GONE;
        }
        if (want && (csts & NVME_CSTS_CFS)) return RDCUNV_E_FATAL;
        if (((csts & NVME_CSTS_RDY) != 0) == (want != 0)) return RDCUNV_OK;
        if (!want && c->StopBound != 0 && c->StopSeq != seq) {
            /* the stop's bound made shorter meanwhile: its disable's share from then */
            seq = c->StopSeq;
            t1 = c->StopT0;
            share = stop_share(c);
            limit_ms = c->ReadyMs;      /* and the controller's own time from CC.EN 0, not the share before */
        }
        if (NOW(c) - t0 >= limit_ms || NOW(c) - t1 >= share) return RDCUNV_E_TIMEOUT;
        c->svc->stall(c->host, 1000);
    }
}

/* CC.EN 0 and CSTS.RDY 0 waited within CAP.TO. A controller that reads
   enabled was left so by the firmware or by an earlier start of this
   driver's; both are disabled the same way (section 4 takes none the BIOS
   uses). */
static int disable(struct rdcunv_ctl *c)
{
    u32 cc = RD(c, NVME_REG_CC);
    int rc;

    if (cc == 0xFFFFFFFFUL) {
        c->Gone = 1;
        return RDCUNV_E_GONE;
    }
    c->Started = 0;
    if (cc & NVME_CC_ENABLE) WR(c, NVME_REG_CC, cc & ~(NVME_CC_ENABLE | NVME_CC_SHN_MASK));
    rc = wait_rdy(c, 0, c->ReadyMs);
    c->Disabled = (u8)(rc == RDCUNV_OK);
    return rc;
}

/* the host's stop asked: no step of a start or a reset is begun after it */
static int halted(struct rdcunv_ctl *c)
{
    return c->svc->halt != NULL && c->svc->halt(c->host);
}

/* the queues of an earlier start are never fetched again: disabled while Bus
   Master is still off */
int rdcunv_quiet(struct rdcunv_ctl *c)
{
    return c->Gone ? RDCUNV_E_GONE : disable(c);
}

/* ' ' and NUL trimmed from the end of an Identify text field */
static void text_of(char *out, const u8 *in, u32 n)
{
    u32 i;

    for (i = 0; i < n; i++) out[i] = (char)((in[i] >= 0x20 && in[i] < 0x7F) ? in[i] : ' ');
    while (n && out[n - 1] == ' ') n--;
    out[n] = 0;
}

static int fatal_rc(int rc)
{
    return rc == RDCUNV_E_GONE || rc == RDCUNV_E_FATAL || rc == RDCUNV_E_TIMEOUT || rc == RDCUNV_E_HALT;
}

/* Get Features, Namespace Write Protection Config, current (section 3) */
static int get_wp(struct rdcunv_ctl *c, u32 nsid, u8 *wp)
{
    NVME_COMMAND cmd;
    int rc;

    rdcunv_zero(&cmd, sizeof(cmd));
    cmd.CDW0.Fields.Opcode = NVME_ADMIN_GET_FEATURES;
    cmd.NSID = nsid;
    cmd.CDW10 = NVME_FEAT_NS_WRITE_PROTECT;        /* SEL 000b: current */
    rc = rdcunv_cmd(c, &c->AdminQueue, &cmd, NVMEWIN_ADMIN_TIMEOUT_MS);
    if (rc == RDCUNV_OK) *wp = (u8)((c->SyncDw0 & NVME_NSWP_STATE_MASK) != 0);
    return rc;
}

/* One namespace read and judged by section 3's rules; kept in c->Ns where
   there is room. A namespace of size 0 (inactive, before NVMe 1.1) is not
   kept. Returns an error only for one that ends the start. */
static int one_ns(struct rdcunv_ctl *c, u32 nsid, int *served)
{
    PNVME_IDENTIFY_NAMESPACE id = (PNVME_IDENTIFY_NAMESPACE)c->mem.id;
    struct rdcunv_ns *ns;
    u32 idx, ds, crc;
    u8 flbas, wp;
    int rc;

    rc = rdcunv_identify(c, nsid, NVME_CNS_NAMESPACE);
    if (rc != RDCUNV_OK) {
        if (fatal_rc(rc)) return rc;
        LOG1(c, "nvme: namespace %u: Identify failed; not served\n", nsid);
        return RDCUNV_OK;
    }
    if (lo32(id->NamespaceSize) == 0 && hi32(id->NamespaceSize) == 0) return RDCUNV_OK;
    if (c->NsSeen >= RDCUNV_MAXSEEN) {
        LOG1(c, "nvme: namespace %u: past the namespaces kept; not served\n", nsid);
        return RDCUNV_OK;
    }
    /* the room of the namespaces still to be served is kept for them: those
       not served do not crowd out a usable one */
    ns = &c->Ns[c->NsSeen];
    rdcunv_zero(ns, sizeof(*ns));
    ns->nsid = nsid;
    ns->sectors = id->NamespaceSize;
    flbas = id->FormattedLbaSize;
    idx = flbas & NVME_FLBAS_INDEX_MASK;
    ns->reason = RDCUNV_NS_SERVED;
    if ((flbas & NVME_FLBAS_INDEX_HI_MASK) || idx > id->NumberOfLbaFormats) {
        ns->reason = RDCUNV_NS_FLBAS;
    } else {
        ds = id->LbaFormats[idx].LbaDataSize;
        if (id->LbaFormats[idx].MetadataSize != 0) ns->reason = RDCUNV_NS_META;
        else if (id->Dps & NVME_DPS_PIT_MASK) ns->reason = RDCUNV_NS_PI;
        else if (ds < 9 || ds > 12) ns->reason = RDCUNV_NS_SSIZE;
        else ns->ssize = 1UL << ds;
    }
    if (ns->reason == RDCUNV_NS_SERVED && *served >= RDCUNV_MAXNS) ns->reason = RDCUNV_NS_LIMIT;
    ns->wprot = (u8)(id->Nsattr & NVME_NSATTR_WP);
    /* the identity: the controller's SN with the NGUID, else the EUI-64, else
       the NSID with NSZE and the format (section 3); key2 the size and format */
    crc = rdcunv_crc32(0, c->SnRaw, sizeof(c->SnRaw));
    if (rdcunv_has_bytes(id->Nguid, sizeof(id->Nguid))) {
        crc = rdcunv_crc32(crc, id->Nguid, sizeof(id->Nguid));
    } else if (rdcunv_has_bytes(id->Eui64, sizeof(id->Eui64))) {
        crc = rdcunv_crc32(crc, id->Eui64, sizeof(id->Eui64));
    } else {
        crc = rdcunv_crc32(crc, &nsid, sizeof(nsid));
        crc = rdcunv_crc32(crc, &id->NamespaceSize, sizeof(id->NamespaceSize));
        crc = rdcunv_crc32(crc, &flbas, 1);
    }
    ns->key = crc;
    crc = rdcunv_crc32(0, &id->NamespaceSize, sizeof(id->NamespaceSize));
    ns->key2 = rdcunv_crc32(crc, &flbas, 1);
    if (ns->reason != RDCUNV_NS_SERVED && c->NsSeen >= RDCUNV_MAXSEEN - (RDCUNV_MAXNS - *served)) {
        LOG2(c, "nvme: namespace %u not served (reason %u), not kept\n", nsid, (u32)ns->reason);
        return RDCUNV_OK;
    }
    c->NsSeen++;
    if (ns->reason != RDCUNV_NS_SERVED) {
        LOG2(c, "nvme: namespace %u not served (reason %u)\n", nsid, (u32)ns->reason);
        return RDCUNV_OK;
    }
    if (c->Nwpc) {
        wp = ns->wprot;
        rc = get_wp(c, nsid, &wp);
        /* an optional query that hangs costs the controller a second start
           without it (bring_up_wp), not its service; NSATTR kept (section 3) */
        if (rc == RDCUNV_E_TIMEOUT && !halted(c)) c->NoWpq = 1;
        if (fatal_rc(rc)) return rc;
        if (rc != RDCUNV_OK) LOG1(c, "nvme: namespace %u: write protection not read; NSATTR kept\n", nsid);
        ns->wprot = wp;
    }
    ns->served = 1;
    (*served)++;
    return RDCUNV_OK;
}

/* the namespaces: the active list where the controller is NVMe 1.1 or later,
   else NSID 1 to NN, RDCUNV_LIST_MAX at a time, the first ones all judged and
   the next ones only while there is room for one more to serve; at most
   RDCUNV_IDS_MAX are read */
static int scan_ns(struct rdcunv_ctl *c)
{
    u32 list[RDCUNV_LIST_MAX];
    u32 n, i, last = 0, total = 0, id;
    int rc, served = 0, more;

    c->NsSeen = 0;
    do {
        n = 0;
        if (c->Version >= RDCUNV_VER_1_1) {
            /* the identifiers past the last one read, in increasing order */
            rc = rdcunv_identify(c, last, NVME_CNS_ACTIVE_NS);
            if (rc != RDCUNV_OK) return rc;
            while (n < RDCUNV_LIST_MAX && (id = ((u32 *)c->mem.id)[n]) != 0) {
                if (id <= (n != 0 ? list[n - 1] : last)) {
                    LOG1(c, "nvme: the namespace list out of order at %u; the rest not read\n", id);
                    break;
                }
                list[n++] = id;
            }
            more = n == RDCUNV_LIST_MAX && ((u32 *)c->mem.id)[n] != 0;
        } else {
            while (n < RDCUNV_LIST_MAX && last + n < c->Nn) {
                list[n] = last + n + 1;
                n++;
            }
            more = last + n < c->Nn;
        }
        for (i = 0; i < n; i++) {
            rc = one_ns(c, list[i], &served);
            if (rc != RDCUNV_OK) return rc;
        }
        if (n != 0) last = list[n - 1];
        total += n;
    } while (more && served < RDCUNV_MAXNS && total < RDCUNV_IDS_MAX);
    if (more) LOG1(c, "nvme: the namespaces past the first %u not read\n", total);
    return RDCUNV_OK;
}

/* NVMe base specification, section 7.6.1: the start, to the namespaces */
static int admin_phase(struct rdcunv_ctl *c, u32 t0);

static int bring_up(struct rdcunv_ctl *c)
{
    u32 n = c->MaxQueueEntries, t0, was;
    u8 had;
    int rc;

    if (c->Gone) return RDCUNV_E_GONE;
    rc = disable(c);
    if (rc != RDCUNV_OK) return rc;
    if (halted(c)) return RDCUNV_E_HALT;
    /* polling only: every interrupt vector masked before the admin queue is
       made (section 9; question 1323 (a)) */
    WR(c, NVME_REG_INTMS, 0xFFFFFFFFUL);
    c->svc->stall(c->host, 1);          /* the call's budget looked at before their four pages are cleared */
    rdcunv_reset_queues(c);
    WR(c, NVME_REG_AQA, ((n - 1) << 16) | (n - 1));
    NvmeWriteReg64(c, NVME_REG_ASQ, c->AdminQueue.SubmissionQueuePhys.QuadPart);
    NvmeWriteReg64(c, NVME_REG_ACQ, c->AdminQueue.CompletionQueuePhys.QuadPart);
    if (halted(c)) return RDCUNV_E_HALT;
    /* CSS NVM, MPS 4 KB, round robin, no shutdown, CRIME 0, 64- and 16-byte entries */
    WR(c, NVME_REG_CC, NVME_CC_CSS_NVM | (0UL << NVME_CC_MPS_SHIFT) | NVME_CC_AMS_RR | NVME_CC_SHN_NONE |
       NVME_CC_IOSQES | NVME_CC_IOCQES | NVME_CC_ENABLE);
    /* the host withholds the write too where its stop is asked while the write waits */
    if (halted(c) && !(RD(c, NVME_REG_CC) & NVME_CC_ENABLE)) return RDCUNV_E_HALT;
    c->Disabled = 0;
    rc = wait_rdy(c, 1, c->EnableMs);
    if (rc != RDCUNV_OK) {
        if (rc == RDCUNV_E_TIMEOUT) LOG(c, "nvme: CSTS.RDY not 1 within the controller's time\n");
        return rc;
    }
    if (halted(c)) return RDCUNV_E_HALT;        /* the stop shuts it down as it is */
    t0 = NOW(c);
    /* the admin commands' 30,000 ms ends each of them too, unless the host's
       own bound over them ends first (section 9) */
    had = c->HasDeadline;
    was = c->DeadlineMs;
    if (!had || (s32)(was - (t0 + RDCUNV_START_ADMIN_MS)) > 0) rdcunv_deadline(c, RDCUNV_START_ADMIN_MS);
    rc = admin_phase(c, t0);
    c->HasDeadline = had;
    c->DeadlineMs = was;
    if (rc != RDCUNV_OK) c->Started = 0;
    return rc;
}

/* after the enable: Identify, the transfer limit, the I/O queues and the namespaces */
static int admin_phase(struct rdcunv_ctl *c, u32 t0)
{
    PNVME_IDENTIFY_CONTROLLER id = (PNVME_IDENTIFY_CONTROLLER)c->mem.id;
    int rc;

    rc = rdcunv_identify(c, 0, NVME_CNS_CONTROLLER);
    if (rc != RDCUNV_OK) return rc;
    rdcunv_copy(c->SnRaw, id->SerialNumber, sizeof(c->SnRaw));
    text_of(c->Serial, id->SerialNumber, 20);
    text_of(c->Model, id->ModelNumber, 40);
    c->Mdts = id->MaxDataTransferSize;
    c->Nn = id->NumberOfNamespaces;
    c->Vwc = (u8)(id->Vwc & 1);
    c->Nwpc = (u8)((id->Nwpc & 1) && !c->NoWpq);
    c->Rtd3eUs = id->Rtd3e;
    if (id->Version) c->Version = id->Version;
    /* section 3: the smallest of MDTS, the bounce buffer and 16 pages */
    c->MaxBytes = RDCUNV_BOUNCE_BYTES;
    if (c->Mdts != 0 && c->Mdts < 4) c->MaxBytes = (u32)NVME_PAGE_SIZE << c->Mdts;
    if (NOW(c) - t0 >= RDCUNV_START_ADMIN_MS) return RDCUNV_E_TIMEOUT;
    rc = rdcunv_create_io(c);
    if (rc != RDCUNV_OK) return rc;
    c->Started = 1;
    if (NOW(c) - t0 >= RDCUNV_START_ADMIN_MS) return RDCUNV_E_TIMEOUT;
    rc = scan_ns(c);
    if (rc == RDCUNV_OK && NOW(c) - t0 >= RDCUNV_START_ADMIN_MS) rc = RDCUNV_E_TIMEOUT;
    return rc;
}

static int bring_up_wp(struct rdcunv_ctl *c)
{
    u8 asked = c->NoWpq;
    int rc = bring_up(c);

    if (rc == RDCUNV_E_TIMEOUT && c->NoWpq && !asked) {
        LOG(c, "nvme: the write protection query timed out; started again without it, NSATTR kept\n");
        rc = bring_up(c);
    }
    return rc;
}

int rdcunv_start(struct rdcunv_ctl *c)
{
    int rc = bring_up_wp(c);

    if (rc != RDCUNV_OK && rc != RDCUNV_E_HALT) LOG1(c, "nvme: the start failed (%d)\n", rc);
    return rc;
}

int rdcunv_ns_count(struct rdcunv_ctl *c)
{
    return c->NsSeen;
}

int rdcunv_ns_get(struct rdcunv_ctl *c, int i, struct rdcunv_ns *out)
{
    if (i < 0 || i >= c->NsSeen) return RDCUNV_E_UNSUP;
    *out = c->Ns[i];
    return RDCUNV_OK;
}

void rdcunv_ids(struct rdcunv_ctl *c, char model[41], char serial[21])
{
    rdcunv_copy(model, c->Model, 41);
    rdcunv_copy(serial, c->Serial, 21);
}

u32 rdcunv_max_sectors(struct rdcunv_ctl *c, u32 ssize)
{
    if (ssize == 0) return 0;
    return c->MaxBytes / ssize;
}

static struct rdcunv_ns *served_ns(struct rdcunv_ctl *c, u32 nsid)
{
    int i;

    for (i = 0; i < c->NsSeen; i++)
        if (c->Ns[i].nsid == nsid && c->Ns[i].served) return &c->Ns[i];
    return NULL;
}

/* Read (02h) or Write (01h) of cnt sectors through the bounce buffer, its
   pages by the PRP rules: PRP1 the first page; PRP2 unused within one page,
   the second page for two, else a PRP list in its own page (section 3) */
int rdcunv_rw(struct rdcunv_ctl *c, u32 nsid, u64 lba, u32 cnt, int write)
{
    struct rdcunv_ns *ns = served_ns(c, nsid);
    NVME_COMMAND cmd;
    u32 bytes, pages, i, *prp;
    u64 end;
    int rc;

    if (c->Gone) return RDCUNV_E_GONE;
    if (ns == NULL || !c->Started) return RDCUNV_E_IO;
    if (cnt == 0 || cnt > rdcunv_max_sectors(c, ns->ssize)) return RDCUNV_E_IO;
    end = lba + cnt;
    if (end < lba || end > ns->sectors) return RDCUNV_E_IO;
    if (write && ns->wprot) return RDCUNV_E_WPROT;
    bytes = cnt * ns->ssize;
    pages = (bytes + NVME_PAGE_MASK) >> NVME_PAGE_SHIFT;
    rdcunv_zero(&cmd, sizeof(cmd));
    cmd.CDW0.Fields.Opcode = (UCHAR)(write ? NVME_CMD_WRITE : NVME_CMD_READ);
    cmd.NSID = nsid;
    cmd.PRP1 = c->mem.bounce_pa;
    if (pages == 2) {
        cmd.PRP2 = c->mem.bounce_pa + NVME_PAGE_SIZE;
    } else if (pages > 2) {
        prp = (u32 *)c->mem.prp;
        for (i = 1; i < pages; i++) {
            prp[(i - 1) * 2] = c->mem.bounce_pa + i * NVME_PAGE_SIZE;
            prp[(i - 1) * 2 + 1] = 0;
        }
        cmd.PRP2 = c->mem.prp_pa;
    }
    cmd.CDW10 = lo32(lba);
    cmd.CDW11 = hi32(lba);
    cmd.CDW12 = cnt - 1;                        /* NLB, zero-based */
    rc = rdcunv_cmd(c, &c->IoQueue, &cmd, RDCUNV_IO_TIMEOUT_MS);
    if (rc == RDCUNV_E_WPROT) ns->wprot = 1;
    return rc;
}

/* Flush (00h) where a volatile write cache is present, else nothing to do */
int rdcunv_flush(struct rdcunv_ctl *c, u32 nsid)
{
    NVME_COMMAND cmd;

    if (c->Gone) return RDCUNV_E_GONE;
    if (served_ns(c, nsid) == NULL || !c->Started) return RDCUNV_E_IO;
    if (!c->Vwc) return RDCUNV_OK;
    rdcunv_zero(&cmd, sizeof(cmd));
    cmd.CDW0.Fields.Opcode = NVME_CMD_FLUSH;
    cmd.NSID = nsid;
    return rdcunv_cmd(c, &c->IoQueue, &cmd, RDCUNV_IO_TIMEOUT_MS);
}

/* section 10: one reset a hang; a second within 60 s of the first is not reset */
int rdcunv_hang(struct rdcunv_ctl *c)
{
    u32 now = NOW(c);

    if (c->Hung && now - c->HangMs < RDCUNV_HANG_WINDOW_MS) return RDCUNV_E_HANG2;
    c->Hung = 1;
    c->HangMs = now;
    return RDCUNV_OK;
}

/* section 10: disabled, the queues zeroed and made again, and the identity
   compared with what was kept: the controller's SN and model, and for each
   namespace served its NSID, identity, size and format */
int rdcunv_reset(struct rdcunv_ctl *c)
{
    struct rdcunv_ns old[RDCUNV_MAXSEEN];
    u32 maxb = c->MaxBytes;
    u8 sn[20];
    char model[sizeof(c->Model)];
    int nold = c->NsSeen, i, rc;
    struct rdcunv_ns *now;

    rdcunv_copy(old, c->Ns, sizeof(old));
    rdcunv_copy(sn, c->SnRaw, sizeof(sn));
    rdcunv_copy(model, c->Model, sizeof(model));
    rc = bring_up_wp(c);
    if (rc == RDCUNV_E_GONE || rc == RDCUNV_E_HALT) return rc;
    if (rc != RDCUNV_OK) {
        LOG1(c, "nvme: the reset failed (%d)\n", rc);
        c->Started = 0;
        return RDCUNV_E_FATAL;
    }
    for (i = 0; i < 20; i++)
        if (sn[i] != c->SnRaw[i]) goto changed;
    for (i = 0; i < (int)sizeof(model) && model[i]; i++)
        if (model[i] != c->Model[i]) goto changed;
    if (i < (int)sizeof(model) && c->Model[i]) goto changed;
    /* a smaller transfer limit than the disks were registered with */
    if (c->MaxBytes < maxb) goto changed;
    for (i = 0; i < nold; i++) {
        if (!old[i].served) continue;
        now = served_ns(c, old[i].nsid);
        if (now == NULL || now->key != old[i].key || now->key2 != old[i].key2 ||
            now->ssize != old[i].ssize || now->sectors != old[i].sectors)
            goto changed;
    }
    return RDCUNV_OK;
changed:
    LOG(c, "nvme: after the reset the controller or a namespace differs\n");
    /* left disabled until the hot plug places it again (section 10) */
    disable(c);
    return RDCUNV_E_CHANGED;
}

int rdcunv_ready(struct rdcunv_ctl *c)
{
    u32 csts;

    if (c->Gone || !c->Started) return 0;
    csts = RD(c, NVME_REG_CSTS);
    if (csts == 0xFFFFFFFFUL) {
        c->Gone = 1;
        return 0;
    }
    return (csts & NVME_CSTS_RDY) && !(csts & NVME_CSTS_CFS);
}

/* section 11, after the host has closed admission and flushed: the normal
   shutdown notification and CSTS.SHST complete waited for at most what is
   left of the bound less the disable's share (the smaller of CAP.TO and a
   quarter of the bound), then CC.EN 0 and CSTS.RDY 0 waited within that
   share. Outcome CLEAN where both completed, NOTCONF where either did not,
   GONE where a register read all ones; the command register's fence and its
   read-back are the host's, which may make it NOTFENCED. */
int rdcunv_stop(struct rdcunv_ctl *c, u32 bound_ms, int *outcome)
{
    return rdcunv_stop_in(c, bound_ms, bound_ms, outcome);
}

/* the disable's share of the stop's bound, and what is left of the bound, as
   it is now: the host may shorten it while the stop's waits are parked */
void rdcunv_stop_bound(struct rdcunv_ctl *c, u32 bound_ms, u32 left_ms)
{
    c->StopBound = bound_ms;
    c->StopLeft = left_ms > bound_ms ? bound_ms : left_ms;
    c->StopT0 = NOW(c);
    c->StopSeq++;
}

static u32 stop_share(struct rdcunv_ctl *c)
{
    u32 share = c->StopBound / 4;
    return share > c->ReadyMs ? c->ReadyMs : share;
}

static u32 stop_left(struct rdcunv_ctl *c)
{
    u32 used = NOW(c) - c->StopT0;
    return used < c->StopLeft ? c->StopLeft - used : 0;
}

/* bound_ms the calling stop's whole bound, which sets the disable's share;
   left_ms what is left of it after the host's drain and flushes */
int rdcunv_stop_in(struct rdcunv_ctl *c, u32 bound_ms, u32 left_ms, int *outcome)
{
    u32 sd_lim, cc, csts;
    int shut, rc;

    *outcome = RDCUNV_OUT_GONE;
    if (c->Gone) return RDCUNV_E_GONE;
    rdcunv_stop_bound(c, bound_ms, left_ms);
    sd_lim = stop_left(c) > stop_share(c) ? stop_left(c) - stop_share(c) : 0;
    cc = RD(c, NVME_REG_CC);
    csts = RD(c, NVME_REG_CSTS);
    if (cc == 0xFFFFFFFFUL || csts == 0xFFFFFFFFUL) {
        c->Gone = 1;
        return RDCUNV_E_GONE;
    }
    c->Started = 0;
    /* nothing to shut down where the controller reads disabled; one enabled
       but not ready, or fatal, cannot be shut down, and the outcome is not
       confirmed */
    shut = !(cc & NVME_CC_ENABLE) && !(csts & NVME_CSTS_RDY);
    if ((cc & NVME_CC_ENABLE) && (csts & NVME_CSTS_RDY) && !(csts & NVME_CSTS_CFS)) {
        if (c->Rtd3eUs / 1000 > sd_lim)
            LOG2(c, "nvme: RTD3E %u ms is longer than the stop's share of %u ms\n", c->Rtd3eUs / 1000, sd_lim);
        WR(c, NVME_REG_CC, (cc & ~NVME_CC_SHN_MASK) | NVME_CC_SHN_NORMAL);
        for (;;) {
            csts = RD(c, NVME_REG_CSTS);
            if (csts == 0xFFFFFFFFUL) {
                c->Gone = 1;
                return RDCUNV_E_GONE;
            }
            if ((csts & NVME_CSTS_SHST_MASK) == NVME_CSTS_SHST_COMPLETE) {
                shut = 1;
                break;
            }
            if (stop_left(c) <= stop_share(c)) break;   /* the rest is the disable's */
            c->svc->stall(c->host, 1000);
        }
        if (!shut) LOG(c, "nvme: the shutdown did not complete within the stop's bound\n");
        cc = RD(c, NVME_REG_CC);
        if (cc == 0xFFFFFFFFUL) {
            c->Gone = 1;
            return RDCUNV_E_GONE;
        }
    }
    WR(c, NVME_REG_CC, cc & ~NVME_CC_ENABLE);
    /* the disable's share of the calling bound, kept whatever the shutdown took */
    rc = wait_rdy(c, 0, stop_left(c) > stop_share(c) ? stop_share(c) : stop_left(c));
    c->StopBound = 0;
    if (rc == RDCUNV_E_GONE) return rc;
    c->Disabled = (u8)(rc == RDCUNV_OK);
    if (!c->Disabled) LOG(c, "nvme: CSTS.RDY not 0 within the stop's bound\n");
    *outcome = (shut && c->Disabled) ? RDCUNV_OUT_CLEAN : RDCUNV_OUT_NOTCONF;
    return RDCUNV_OK;
}

/* section 11's direct fence of an abandoned stack: CC.EN 0, no wait */
void rdcunv_fence_now(struct rdcunv_ctl *c)
{
    u32 cc;

    c->Started = 0;
    if (c->Gone) return;
    cc = RD(c, NVME_REG_CC);
    if (cc == 0xFFFFFFFFUL) {
        c->Gone = 1;
        return;
    }
    WR(c, NVME_REG_CC, cc & ~NVME_CC_ENABLE);
    c->Disabled = 0;
}

int rdcunv_disabled(struct rdcunv_ctl *c)
{
    u32 csts;

    if (c->Disabled || c->Gone) return c->Disabled;
    csts = RD(c, NVME_REG_CSTS);
    if (csts == 0xFFFFFFFFUL) {
        c->Gone = 1;
        return 0;
    }
    if (!(RD(c, NVME_REG_CC) & NVME_CC_ENABLE) && !(csts & NVME_CSTS_RDY)) c->Disabled = 1;
    return c->Disabled;
}
