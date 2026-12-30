/* nvmodel.c - a model of an NVMe controller for the host tests of the DOS
   driver's NVMe core (design record 0052, section 15).

   Written new in rdc-usb-dos from the NVM Express Base Specification
   (revision 1.4: 3.1 the registers, 4.3 PRP entries, 5 the admin commands,
   6 the NVM commands, 7.6 the initialization and shutdown); test code, not
   a driver of this project. Commands are taken when their submission
   doorbell is written and completed at once unless a fault holds them; the
   time is the model's own, moved by the core's stall. */
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <stdarg.h>
#include "nvmodel.h"

void *nvm_ptr(struct nvm *m, u32 pa)
{
    if (pa < NVM_PA_BASE || pa - NVM_PA_BASE >= NVM_ARENA) return NULL;
    return m->arena + (pa - NVM_PA_BASE);
}

u32 nvm_pa(struct nvm *m, void *p)
{
    return NVM_PA_BASE + (u32)((u8 *)p - m->arena);
}

/* the pool pages: six 4 KB pages, then the 64 KB bounce, page aligned */
void nvm_mem(struct nvm *m, struct rdcunv_mem *mem)
{
    u8 *a = m->arena;

    memset(mem, 0, sizeof(*mem));
    mem->asq = a;           mem->asq_pa = nvm_pa(m, a);
    mem->acq = a + 0x1000;  mem->acq_pa = nvm_pa(m, a + 0x1000);
    mem->iosq = a + 0x2000; mem->iosq_pa = nvm_pa(m, a + 0x2000);
    mem->iocq = a + 0x3000; mem->iocq_pa = nvm_pa(m, a + 0x3000);
    mem->prp = a + 0x4000;  mem->prp_pa = nvm_pa(m, a + 0x4000);
    mem->id = a + 0x5000;   mem->id_pa = nvm_pa(m, a + 0x5000);
    mem->bounce = a + 0x10000; mem->bounce_pa = nvm_pa(m, a + 0x10000);
}

void nvm_init(struct nvm *m)
{
    memset(m, 0, sizeof(*m));
    m->mqes = 63;
    m->to = 4;                  /* 2,000 ms */
    m->css = 1;
    m->vs = 0x00010400;
    m->barlen = 0x4000;
    m->rdy_delay_ms = 3;
    m->dis_delay_ms = 2;
    m->shst_delay_ms = 5;
    m->mdts = 5;
    m->rtd3e_us = 1000;
    m->vwc = 1;
    strcpy(m->sn, "SN0001              ");
    strcpy(m->mn, "Model NVMe Disk");
    m->budget_us = 5000;
}

void nvm_add_ns(struct nvm *m, u32 nsid, u8 lbads)
{
    struct nvm_ns *n;

    if (m->nns >= NVM_NSMAX) {
        printf("FAILED: the model holds %d namespaces at most\n", NVM_NSMAX);
        exit(1);
    }
    n = &m->ns[m->nns++];

    memset(n, 0, sizeof(*n));
    n->nsid = nsid;
    n->nsze = NVM_DISK_SECTORS;
    n->lbads = lbads;
    n->nlbaf = 0;
    n->nguid[0] = (u8)nsid;
    n->nguid[15] = 0x5A;
    n->data = (u8 *)calloc(NVM_DISK_SECTORS, 1UL << lbads);
    if (m->track) n->dur = (u8 *)calloc(NVM_DISK_SECTORS, 1UL << lbads);
}

static struct nvm_ns *find_ns(struct nvm *m, u32 nsid)
{
    int i;

    for (i = 0; i < m->nns; i++)
        if (m->ns[i].nsid == nsid) return &m->ns[i];
    return NULL;
}

/* the cache written out (commit) or lost; one namespace, or all with 0 */
static void cache(struct nvm *m, u32 nsid, int commit)
{
    int i;

    for (i = 0; i < m->nns; i++) {
        struct nvm_ns *n = &m->ns[i];
        if (n->dur == NULL || (nsid != 0 && n->nsid != nsid)) continue;
        if (commit) memcpy(n->dur, n->data, NVM_DISK_SECTORS << n->lbads);
        else memcpy(n->data, n->dur, NVM_DISK_SECTORS << n->lbads);
    }
}

void nvm_cut(struct nvm *m)
{
    cache(m, 0, 0);
    m->held = 0;
    m->gone = 1;
}

static void io_cmd(struct nvm *m, NVME_COMMAND *c);

static u32 cap_lo(struct nvm *m) { return (m->mqes & 0xFFFF) | (m->to << 24); }
static u32 cap_hi(struct nvm *m)
{
    return (m->dstrd & 0xF) | (m->css ? 0x20 : 0) | ((m->mpsmin & 0xF) << 16) | (m->crwms ? 0x08000000UL : 0);
}

static u32 stride(struct nvm *m) { return 4UL << m->dstrd; }

void nvm_tick(struct nvm *m)
{
    if (m->en_pending && m->now_ms - m->en_ms >= m->rdy_delay_ms) {
        m->en_pending = 0;
        m->csts |= NVME_CSTS_RDY;
        if (m->cfs_on_enable) m->csts |= NVME_CSTS_CFS;
    }
    if (m->dis_pending && m->now_ms - m->dis_ms >= m->dis_delay_ms) {
        m->dis_pending = 0;
        m->csts &= ~(NVME_CSTS_RDY | NVME_CSTS_SHST_MASK);
    }
    if (m->shn_pending && m->shst_delay_ms != 0xFFFFFFFFUL && m->now_ms - m->shn_ms >= m->shst_delay_ms) {
        m->shn_pending = 0;
        m->csts = (m->csts & ~NVME_CSTS_SHST_MASK) | NVME_CSTS_SHST_COMPLETE;
        cache(m, 0, 1);
    }
    if (m->held && m->hold_ms != 0 && m->now_ms - m->held_at >= m->hold_ms && !m->gone) {
        NVME_COMMAND held = m->held_cmd;
        m->held = 0;
        if ((m->cc & NVME_CC_ENABLE) && (m->csts & NVME_CSTS_RDY) && (m->dma_ok == NULL || m->dma_ok(m))) {
            m->late_ran++;
            io_cmd(m, &held);
        }
    }
}

static void post(struct nvm *m, int q, u16 cid, u16 sqid, u16 sc, u32 dw0)
{
    NVME_COMPLETION *e;

    if (m->lose_next > 0) {
        m->lose_next--;
        return;
    }
    if (q == 0 && m->stall_admin) return;
    if ((m->cqt[q] + 1) % m->cqsz[q] == m->cqh[q]) {
        m->cq_overflow++;           /* the host has not given the entries back by its head doorbell */
        return;
    }
    e = (NVME_COMPLETION *)nvm_ptr(m, m->cqpa[q] + m->cqt[q] * 16);
    if (e == NULL) return;
    e->DW0 = dw0;
    e->DW1 = 0;
    e->SQHead = (u16)m->sqh[q];
    e->SQID = sqid;
    e->CID = cid;
    e->Status = (u16)((sc << 1) | (m->cqphase[q] & 1));
    m->cqt[q]++;
    if (m->cqt[q] == m->cqsz[q]) {
        m->cqt[q] = 0;
        m->cqphase[q] ^= 1;
    }
    if (m->bogus_next > 0) {
        /* after the command's own: a walk that takes any completion for its command ends on this one */
        m->bogus_next--;
        post(m, q, (u16)(cid ^ 0x8000), sqid, NVME_SC_INTERNAL, 0);
    }
}

static void put_text(u8 *d, const char *s, u32 n)
{
    u32 i, l = (u32)strlen(s);

    for (i = 0; i < n; i++) d[i] = (u8)(i < l ? s[i] : ' ');
}

/* the data pointer of a transfer of len bytes by the PRP rules; NULL where
   the entries break them (counted in prp_bad) */
static int prp_check(struct nvm *m, NVME_COMMAND *c, u32 len, u32 *pages, u32 *n)
{
    u32 p1 = (u32)c->PRP1, p2 = (u32)c->PRP2, i, cnt = (len + 4095) / 4096;
    u32 *list;

    *n = cnt;
    if (p1 & 0xFFF) goto bad;           /* the core's bounce is page aligned: no offset */
    pages[0] = p1;
    if (nvm_ptr(m, p1) == NULL) goto bad;
    if (cnt == 1) {
        if (p2 != 0) goto bad;
        m->prp1++;
        return 1;
    }
    if (cnt == 2) {
        if (p2 & 0xFFF) goto bad;
        pages[1] = p2;
        if (nvm_ptr(m, p2) == NULL) goto bad;
        m->prp2++;
        return 1;
    }
    if (p2 & 7) goto bad;
    list = (u32 *)nvm_ptr(m, p2);
    if (list == NULL || cnt - 1 > 512) goto bad;
    for (i = 1; i < cnt; i++) {
        if (list[(i - 1) * 2 + 1] != 0 || (list[(i - 1) * 2] & 0xFFF)) goto bad;
        pages[i] = list[(i - 1) * 2];
        if (nvm_ptr(m, pages[i]) == NULL) goto bad;
    }
    m->prplist++;
    return 1;
bad:
    m->prp_bad++;
    return 0;
}

static void io_cmd(struct nvm *m, NVME_COMMAND *c)
{
    struct nvm_ns *n = find_ns(m, c->NSID);
    u16 cid = c->CDW0.Fields.CommandId;
    u8 op = c->CDW0.Fields.Opcode;
    u32 pages[17], np, ss, cnt, i, lba;
    u8 *d;

    m->io_cmds++;
    if (m->cut_op == op + 1) {
        m->cut_op = 0;
        m->fired++;
        nvm_cut(m);
        return;
    }
    if (m->hold_op == op + 1) {
        m->hold_op = 0;
        m->fired++;
        m->held = 1;
        m->held_cmd = *c;
        m->held_at = m->now_ms;
        return;
    }
    if (op == NVME_CMD_FLUSH) {
        int bad = m->fail_flush || m->fail_op == op + 1;
        m->flushes++;
        if (m->fail_op == op + 1) {
            m->fail_op = 0;
            m->fired++;
        }
        if (!bad) cache(m, c->NSID, 1);
        post(m, 1, cid, 1, bad ? NVME_SC_INTERNAL : 0, 0);
        return;
    }
    if (n == NULL || (op != NVME_CMD_READ && op != NVME_CMD_WRITE)) {
        post(m, 1, cid, 1, NVME_SC_INVALID_NS, 0);
        return;
    }
    ss = 1UL << n->lbads;
    cnt = (c->CDW12 & 0xFFFF) + 1;
    lba = c->CDW10;
    if (cnt * ss > 16 * 4096 || !prp_check(m, c, cnt * ss, pages, &np)) {
        post(m, 1, cid, 1, NVME_SC_INVALID_FIELD, 0);
        return;
    }
    if (op == NVME_CMD_WRITE && (n->nsattr & 1 || n->wps)) {
        post(m, 1, cid, 1, NVME_SC_NS_WRITE_PROTECTED, 0);
        return;
    }
    if (c->CDW11 != 0 || lba + cnt > NVM_DISK_SECTORS) {
        post(m, 1, cid, 1, NVME_SC_LBA_RANGE, 0);
        return;
    }
    if (m->fail_op == op + 1) {
        /* a write failed part way: its first half is in the cache */
        m->fail_op = 0;
        m->fired++;
        if (op == NVME_CMD_WRITE)
            for (i = 0; i < cnt * ss / 2; i++) n->data[lba * ss + i] = *(u8 *)nvm_ptr(m, pages[i / 4096] + (i % 4096));
        post(m, 1, cid, 1, NVME_SC_INTERNAL, 0);
        return;
    }
    for (i = 0; i < cnt * ss; i++) {
        d = (u8 *)nvm_ptr(m, pages[i / 4096] + (i % 4096));
        if (op == NVME_CMD_READ) *d = n->data[lba * ss + i];
        else n->data[lba * ss + i] = *d;
    }
    if (op == NVME_CMD_READ) m->reads++;
    else m->writes++;
    post(m, 1, cid, 1, 0, 0);
}

static void admin_cmd(struct nvm *m, NVME_COMMAND *c)
{
    u16 cid = c->CDW0.Fields.CommandId, qid, qs;
    u8 op = c->CDW0.Fields.Opcode;
    u8 *buf;
    struct nvm_ns *n;
    int i, k;

    m->admin_cmds++;
    switch (op) {
    case NVME_ADMIN_IDENTIFY:
        buf = (u8 *)nvm_ptr(m, (u32)c->PRP1);
        if (buf == NULL || c->PRP2 != 0) {
            post(m, 0, cid, 0, NVME_SC_INVALID_FIELD, 0);
            return;
        }
        memset(buf, 0, 4096);
        if (c->CDW10 == NVME_CNS_CONTROLLER) {
            NVME_IDENTIFY_CONTROLLER *id = (NVME_IDENTIFY_CONTROLLER *)buf;
            put_text(id->SerialNumber, m->sn, 20);
            put_text(id->ModelNumber, m->mn, 40);
            id->MaxDataTransferSize = m->mdts;
            id->Version = m->vs;
            id->Rtd3e = m->rtd3e_us;
            id->NumberOfNamespaces = 0;
            for (i = 0; i < m->nns; i++)
                if (m->ns[i].nsid > id->NumberOfNamespaces) id->NumberOfNamespaces = m->ns[i].nsid;
            id->Vwc = m->vwc;
            id->Nwpc = m->nwpc;
        } else if (c->CDW10 == NVME_CNS_ACTIVE_NS) {
            u32 *l = (u32 *)buf;
            for (i = 0, k = 0; i < m->nns; i++)
                if (m->ns[i].nsid > c->NSID) l[k++] = m->ns[i].nsid;
        } else if (c->CDW10 == NVME_CNS_NAMESPACE) {
            NVME_IDENTIFY_NAMESPACE *id = (NVME_IDENTIFY_NAMESPACE *)buf;
            n = find_ns(m, c->NSID);
            if (n == NULL) {
                if (m->vs < 0x00010100) {
                    post(m, 0, cid, 0, 0, 0);       /* inactive: zero data */
                    return;
                }
                post(m, 0, cid, 0, NVME_SC_INVALID_NS, 0);
                return;
            }
            id->NamespaceSize = n->nsze;
            id->NamespaceCapacity = n->nsze;
            id->NumberOfLbaFormats = n->nlbaf;
            id->FormattedLbaSize = n->flbas;
            id->Dps = n->dps;
            id->Nsattr = n->nsattr;
            memcpy(id->Nguid, n->nguid, 16);
            memcpy(id->Eui64, n->eui, 8);
            id->LbaFormats[n->flbas & 0xF].LbaDataSize = n->lbads;
            id->LbaFormats[n->flbas & 0xF].MetadataSize = n->ms;
        } else {
            post(m, 0, cid, 0, NVME_SC_INVALID_FIELD, 0);
            return;
        }
        post(m, 0, cid, 0, 0, 0);
        return;
    case NVME_ADMIN_CREATE_CQ:
        qid = (u16)(c->CDW10 & 0xFFFF);
        qs = (u16)((c->CDW10 >> 16) + 1);
        m->cdw11_create_cq = c->CDW11;
        if (qid != 1 || !(c->CDW11 & 1) || qs > m->mqes + 1) {
            post(m, 0, cid, 0, NVME_SC_INVALID_FIELD, 0);
            return;
        }
        m->cqpa[1] = (u32)c->PRP1;
        m->cqsz[1] = qs;
        m->cqt[1] = 0;
        m->cqphase[1] = 1;
        m->iocq = 1;
        post(m, 0, cid, 0, 0, 0);
        return;
    case NVME_ADMIN_CREATE_SQ:
        qid = (u16)(c->CDW10 & 0xFFFF);
        qs = (u16)((c->CDW10 >> 16) + 1);
        if (m->fail_create_sq || qid != 1 || !m->iocq || (c->CDW11 >> 16) != 1 || qs > m->mqes + 1) {
            post(m, 0, cid, 0, NVME_SC_INVALID_FIELD, 0);
            return;
        }
        m->sqpa[1] = (u32)c->PRP1;
        m->sqsz[1] = qs;
        m->sqh[1] = m->sqt[1] = 0;
        m->iosq = 1;
        post(m, 0, cid, 0, 0, 0);
        return;
    case NVME_ADMIN_DELETE_SQ:
    case NVME_ADMIN_DELETE_CQ:
        qid = (u16)(c->CDW10 & 0xFFFF);
        if (qid != 1 || (op == NVME_ADMIN_DELETE_SQ ? !m->iosq : (!m->iocq || m->iosq))) {
            post(m, 0, cid, 0, NVME_SC_INVALID_FIELD, 0);
            return;
        }
        if (op == NVME_ADMIN_DELETE_SQ) m->iosq = 0;
        else m->iocq = 0;
        post(m, 0, cid, 0, 0, 0);
        return;
    case NVME_ADMIN_GET_FEATURES:
        if (m->fail_wp_feature == 2) return;    /* never completes */
        if ((c->CDW10 & 0xFF) == NVME_FEAT_NS_WRITE_PROTECT && m->nwpc && !m->fail_wp_feature) {
            n = find_ns(m, c->NSID);
            post(m, 0, cid, 0, n ? 0 : NVME_SC_INVALID_NS, n ? n->wps : 0);
            return;
        }
        post(m, 0, cid, 0, NVME_SC_INVALID_FIELD, 0);
        return;
    default:
        post(m, 0, cid, 0, NVME_SC_INVALID_OPCODE, 0);
        return;
    }
}

static void run_sq(struct nvm *m, int q)
{
    NVME_COMMAND *c;

    if (!(m->cc & NVME_CC_ENABLE) || !(m->csts & NVME_CSTS_RDY)) return;
    while (m->sqh[q] != m->sqt[q]) {
        c = (NVME_COMMAND *)nvm_ptr(m, m->sqpa[q] + m->sqh[q] * 64);
        m->sqh[q] = (m->sqh[q] + 1) % m->sqsz[q];
        if (c == NULL) return;
        m->cmds++;
        if (m->cfs_on_cmd == (int)c->CDW0.Fields.Opcode + 1 + (q ? 0 : 0x100)) {
            m->csts |= NVME_CSTS_CFS;
            m->cfs_on_cmd = 0;
            m->fired++;
            continue;
        }
        if (q == 0) admin_cmd(m, c);
        else io_cmd(m, c);
    }
}

static void reset_ctl(struct nvm *m)
{
    m->held = 0;
    m->iocq = m->iosq = 0;
    m->sqh[0] = m->sqt[0] = m->cqt[0] = m->cqh[0] = 0;
    m->sqh[1] = m->sqt[1] = m->cqt[1] = m->cqh[1] = 0;
    m->cqphase[0] = m->cqphase[1] = 1;
    m->csts &= ~NVME_CSTS_CFS;
}

static u32 rd32(void *h, u32 off)
{
    struct nvm *m = (struct nvm *)h;

    nvm_tick(m);
    if (m->gone) return 0xFFFFFFFFUL;
    switch (off) {
    case NVME_REG_CAP: return cap_lo(m);
    case NVME_REG_CAP + 4: return cap_hi(m);
    case NVME_REG_VS: return m->vs;
    case NVME_REG_INTMS: return m->intms;
    case NVME_REG_CC: return m->cc;
    case NVME_REG_CSTS: return m->csts;
    case NVME_REG_AQA: return m->aqa;
    case NVME_REG_CRTO: return m->crwmt;
    }
    return 0;
}

static void wr32(void *h, u32 off, u32 v)
{
    struct nvm *m = (struct nvm *)h;
    u32 db, q;

    nvm_tick(m);
    if (m->gone) {
        m->writes_after_gone++;
        return;
    }
    if (off >= 0x1000) {
        db = (off - 0x1000) / stride(m);
        q = db / 2;
        if (q > 1 || off + 4 > m->barlen) return;
        if (db & 1) {
            m->cqh[q] = v;
        } else {
            m->sqt[q] = v;
            run_sq(m, (int)q);
        }
        return;
    }
    switch (off) {
    case NVME_REG_INTMS: m->intms |= v; return;
    case NVME_REG_AQA: m->aqa = v; return;
    case NVME_REG_ASQ: m->asq_lo = v; return;
    case NVME_REG_ASQ + 4: m->asq_hi = v; return;
    case NVME_REG_ACQ: m->acq_lo = v; return;
    case NVME_REG_ACQ + 4: m->acq_hi = v; return;
    case NVME_REG_CC:
        m->last_wr_cc = v;
        if ((v & NVME_CC_ENABLE) && !(m->cc & NVME_CC_ENABLE)) {
            reset_ctl(m);
            m->sqpa[0] = m->asq_lo;
            m->cqpa[0] = m->acq_lo;
            m->sqsz[0] = (m->aqa & 0xFFF) + 1;
            m->cqsz[0] = ((m->aqa >> 16) & 0xFFF) + 1;
            m->en_pending = 1;
            m->dis_pending = 0;
            m->en_ms = m->now_ms;
        } else if (!(v & NVME_CC_ENABLE) && (m->cc & NVME_CC_ENABLE)) {
            m->en_pending = 0;
            m->dis_pending = 1;
            m->dis_ms = m->now_ms;
            if (m->reset_loses && (m->csts & NVME_CSTS_SHST_MASK) != NVME_CSTS_SHST_COMPLETE) cache(m, 0, 0);
            reset_ctl(m);
        }
        if ((v & NVME_CC_SHN_MASK) == NVME_CC_SHN_NORMAL && (m->cc & NVME_CC_SHN_MASK) == 0) {
            m->shn_pending = 1;
            m->shn_ms = m->now_ms;
            m->csts = (m->csts & ~NVME_CSTS_SHST_MASK) | NVME_CSTS_SHST_OCCURRING;
        }
        m->cc = v;
        nvm_tick(m);
        return;
    }
}

/* the host's stall: the model's time moves; past the call's budget the work
   stack would park (counted), and the call starts again with a full budget */
static void stall(void *h, u32 us)
{
    struct nvm *m = (struct nvm *)h;

    m->stalls++;
    if (m->now_ms > 100000000UL) {
        /* a wait that never ends: an altered copy that loops is failed, not left running */
        printf("FAILED: a wait of more than 100,000 s of the model's time\n");
        exit(1);
    }
    m->us_acc += us;
    m->call_us += us;
    while (m->us_acc >= 1000) {
        m->us_acc -= 1000;
        m->now_ms++;
    }
    if (m->call_us > m->budget_us) {
        m->parks++;
        m->call_us = 0;
    }
    nvm_tick(m);
}

static u32 ms(void *h)
{
    return ((struct nvm *)h)->now_ms;
}

static void log_(void *h, const char *fmt, ...)
{
    va_list ap;

    (void)h;
    if (getenv("NVTEST_LOG") == NULL) return;
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
}

static int halt(void *h)
{
    struct nvm *m = (struct nvm *)h;
    return m->halt_after != 0 && m->admin_cmds >= m->halt_after;
}

const struct rdcunv_svc nvm_svc = { rd32, wr32, stall, ms, log_, halt };
