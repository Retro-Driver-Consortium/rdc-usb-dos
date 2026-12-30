/* rdcunvb.c - RDCUCORE.BIN: the NVMe block glue: each namespace a controller
   serves is one disk of the block layer (src/common/rdcublk.c), a struct
   blkdev of kind DK_NVME, and its reads, writes and flushes run over the
   command core (rdcunvs.c) through the controller's bounce buffer (design
   record 0052, sections 3, 9 and 10; questions 1115 (a), 1320 (a), 1321 (a)
   and 1324 (a)).

   Written new in rdc-usb-dos from the record and the NVM Express Base
   Specification (revision 1.4: 5.15.2, Identify Namespace's NSZE, FLBAS,
   LBAF and NSATTR; 6.8, 6.9 and 6.14, Flush, Read and Write); not from
   rdc-nvmewin, whose read and write build and PRP run take ScsiPort's SRB.
   The read and write command, its PRP entries and the bounce buffer's pages
   are the core's (rdcunv_rw); here: the disk's fields, the copy between the
   block layer's buffer and the controller's bounce buffer, the ownership of
   the controller for each request (the host's, rdcunvd.c), and what each of
   the core's results means to the block layer.

   Every function runs inside a call into the image, interrupts off. The
   blkops run in the request slot (the worker's stack), where a command's
   waits park through the host's stall.

   Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng. */
#include "rdcunvg.h"

/* the block layer's results (rdcublk.c, dev_rw): -2 ends its retries as a
   disk not there, -3 is a write-protect error, BLK_WRITE_UNCERTAIN a write
   that may have reached the medium */
#define B_ERR       (-1)
#define B_NOTREADY  (-2)
#define B_WPROT     (-3)

static int nb_rw(struct blkdev *d, u64 lba, u32 cnt, void *buf, int write);
static int nb_flush(struct blkdev *d);
static int nb_ready(struct blkdev *d);
static struct blkops nb_ops = { nb_rw, nb_flush, nb_ready };

#define MARKS 8
static struct mark {
    u32 ident, loc, gen;
    u8 on, taken;               /* taken: told taken away since it was marked */
    u8 lost, told;              /* while on: data may be lost; a safe removal was refused since */
    u8 owed;                    /* started again after such a loss: one refusal owed */
} marks[MARKS];
static u8 marks_full;           /* more drives marked than are kept: every drive is */
static u8 owed_full;            /* a refusal owed gave its place up: any drive's next removal is refused once */

static struct mark *mark_of(u32 ident)
{
    u32 i;
    for (i = 0; i < MARKS; i++)
        if (marks[i].on && marks[i].ident == ident) return &marks[i];
    return NULL;
}

/* the place of ident: its own, else a free one, else that of a refusal owed */
static struct mark *place_of(u32 ident)
{
    struct mark *spare = NULL;
    u32 i;
    for (i = 0; i < MARKS; i++) {
        if ((marks[i].on || marks[i].owed) && marks[i].ident == ident) return &marks[i];
        if (!marks[i].on && (spare == NULL || (spare->owed && !marks[i].owed))) spare = &marks[i];
    }
    if (spare != NULL && spare->owed) owed_full = 1;
    if (spare != NULL) rdcunv_zero(spare, sizeof(*spare));
    return spare;
}

static int holds_data(const struct rdcu_nvc *c)
{
    u32 k;
    for (k = 0; k < c->nd; k++)
        if (c->disk[k].dirty) return 1;
    return 0;
}

void rdcu_nvb_forget(void)
{
    rdcunv_zero(marks, sizeof(marks));
    marks_full = 0;
    owed_full = 0;
}

void rdcu_nvb_served(struct rdcu_nvc *c)
{
    struct mark *m;
    u32 id = rdcunv_crc32(0, c->core->SnRaw, sizeof(c->core->SnRaw));

    id = rdcunv_crc32(id, c->core->Model, sizeof(c->core->Model));
    c->ident = id != 0 ? id : 1;
    m = mark_of(c->ident);
    if (m == NULL) return;
    if (m->taken) {
        m->on = 0;              /* started again after it was taken away */
        if (m->lost && !m->told) m->owed = 1;
        m->taken = m->lost = m->told = 0;
        return;
    }
    m->loc = c->loc;
    m->gen = c->gen;
    kprintf("nvme: a drive not safe since an earlier failure: no write to it until it is taken out\n");
}

void rdcu_nvb_unsafe(struct rdcu_nvc *c)
{
    struct mark *m;

    if (c->ident == 0) return;  /* no disk of it was ever served here: nothing written to it */
    m = mark_of(c->ident);
    if (m == NULL) {
        m = place_of(c->ident);
        if (m == NULL) {
            marks_full = 1;
            return;
        }
        m->ident = c->ident;
        m->on = 1;
        m->taken = m->lost = m->told = 0;
        kprintf("nvme: data written to the drive may be lost: no further write to it\n");
    } else if (m->loc != c->loc || m->gen != c->gen) {
        m->taken = 0;           /* a later start's failure */
        if (holds_data(c)) m->told = 0;
    }
    if (holds_data(c)) m->lost = 1;
    m->loc = c->loc;
    m->gen = c->gen;
}

int rdcu_nvb_is_unsafe(const struct rdcu_nvc *c)
{
    u32 i;

    if (marks_full) return 1;
    if (c->ident != 0) return mark_of(c->ident) != NULL;
    /* not identified yet: one marked at its place and not told taken away */
    for (i = 0; i < MARKS; i++)
        if (marks[i].on && !marks[i].taken && marks[i].loc == c->loc) return 1;
    return 0;
}

unsigned long rdcu_nvb_unsafe_gone(void)
{
    unsigned long n = marks_full;
    u32 i, j, k;

    for (i = 0; i < MARKS; i++) {
        int here = 0;
        if (!marks[i].on) continue;
        for (j = 0; j < RDCU_NV_MAXCTL; j++) {
            const struct rdcu_nvc *c = &rdcu_nvc[j];
            if (c->ident != marks[i].ident) continue;
            for (k = 0; k < c->nd; k++)
                if (c->disk[k].reg && !c->disk[k].out && c->disk[k].d.present) here = 1;
        }
        if (!here) n++;
    }
    /* and one whose stop is under way, its disks out already: not confirmed yet */
    for (j = 0; j < RDCU_NV_MAXCTL; j++) {
        const struct rdcu_nvc *c = &rdcu_nvc[j];
        int here = 0;
        if (c->state != RDCU_NV_LIVE || !c->closed || c->ident == 0 || mark_of(c->ident) != NULL) continue;
        for (k = 0; k < c->nd; k++)
            if (c->disk[k].reg && !c->disk[k].out && c->disk[k].d.present) here = 1;
        if (!here) n++;
    }
    return n;
}

void rdcu_nvb_lost(struct rdcu_nvc *c)
{
    struct mark *m = mark_of(c->ident);
    if (m != NULL) m->lost = 1;
}

int rdcu_nvb_owed(const struct rdcu_nvc *c)
{
    u32 i;
    for (i = 0; i < MARKS; i++)
        if (c->ident != 0 && marks[i].owed && marks[i].ident == c->ident) return 1;
    return c->ident != 0 && owed_full;
}

void rdcu_nvb_told(struct rdcu_nvc *c)
{
    u32 i;
    owed_full = 0;
    for (i = 0; i < MARKS; i++) {
        if (marks[i].ident != c->ident) continue;
        marks[i].owed = 0;
        if (marks[i].on && !marks[i].taken) marks[i].told = 1;
    }
}

void rdcu_nvb_taken(u32 loc, u32 gen)
{
    u32 i;

    for (i = 0; i < MARKS; i++)
        if (marks[i].on && marks[i].loc == loc && marks[i].gen == gen) marks[i].taken = 1;
}

static void text_copy(char *out, const char *in, u32 n)
{
    u32 i;
    for (i = 0; i + 1 < n && in[i]; i++) out[i] = in[i];
    out[i] = 0;
}

static void make_one(struct rdcu_nvc *c, struct rdcu_nvd *n, const struct rdcunv_ns *ns, u32 max,
                     const char *model, const char *serial);

u32 rdcu_nvb_make(struct rdcu_nvc *c)
{
    struct rdcunv_ns ns;
    struct rdcu_nvd *n;
    char model[41], serial[21];
    int i, count = rdcunv_ns_count(c->core);
    u32 max;

    c->nd = 0;
    rdcunv_ids(c->core, model, serial);
    for (i = 0; i < count && c->nd < RDCUNV_MAXNS; i++) {
        if (rdcunv_ns_get(c->core, i, &ns) != RDCUNV_OK || !ns.served) continue;
        /* section 3: never 0, which the block layer would take as 128; a
           limit below one sector leaves the namespace out */
        max = rdcunv_max_sectors(c->core, ns.ssize);
        if (max == 0) {
            kprintf("nvme: namespace %lu: a transfer limit below one sector; not served\n", ns.nsid);
            continue;
        }
        n = &c->disk[c->nd];
        /* removable 1: a tunnel can go at any moment, so slot units and the
           changed-disk rule, as a USB stick's (section 3) */
        make_one(c, n, &ns, max, model, serial);
        c->nd++;
    }
    return c->nd;
}

/* one disk made from a served namespace, in entry n */
static void make_one(struct rdcu_nvc *c, struct rdcu_nvd *n, const struct rdcunv_ns *ns, u32 max,
                     const char *model, const char *serial)
{
    rdcunv_zero(n, sizeof(*n));
    n->c = c;
    n->nsid = ns->nsid;
    n->d.ops = &nb_ops;
    n->d.priv = n;
    n->d.kind = DK_NVME;
    n->d.key = ns->key;
    n->d.key2 = ns->key2;
    n->d.sectors = ns->sectors;
    n->d.ssize = ns->ssize;
    n->d.maxxfer = max;
    n->d.removable = 1;
    n->d.present = 1;
    n->d.wprot = ns->wprot;
    text_copy(n->d.model, model, sizeof(n->d.model));
    text_copy(n->d.serial, serial, sizeof(n->d.serial));
    n->used = 1;
}

/* After a reset the core reports as the same controller: each namespace it
   serves now has a disk, one served anew getting its own (registered by the
   worker), one no longer served taken away; the others keep their disk,
   their write protection as read now */
void rdcu_nvb_resync(struct rdcu_nvc *c)
{
    struct rdcunv_ns ns;
    char model[41], serial[21];
    int i, count = rdcunv_ns_count(c->core), found;
    u32 k, max;

    rdcunv_ids(c->core, model, serial);
    for (k = 0; k < c->nd; k++) {
        struct rdcu_nvd *n = &c->disk[k];
        if (!n->used || n->out) continue;
        for (i = found = 0; i < count && !found; i++)
            if (rdcunv_ns_get(c->core, i, &ns) == RDCUNV_OK && ns.served && ns.nsid == n->nsid &&
                ns.key == n->d.key && ns.key2 == n->d.key2) {
                found = 1;
                n->d.wprot = ns.wprot;
            }
        if (!found) {
            kprintf("nvme: disk %s (namespace %lu) no longer served after the reset\n", n->d.model, n->nsid);
            n->d.present = 0;
            n->out = 1;
        }
    }
    for (i = 0; i < count; i++) {
        if (rdcunv_ns_get(c->core, i, &ns) != RDCUNV_OK || !ns.served) continue;
        for (k = found = 0; k < c->nd; k++)
            if (c->disk[k].used && !c->disk[k].out && c->disk[k].nsid == ns.nsid) found = 1;
        if (found) continue;
        max = rdcunv_max_sectors(c->core, ns.ssize);
        if (max == 0) continue;
        /* a free entry: never used, or out of the block layer already */
        for (k = 0; k < RDCUNV_MAXNS && (c->disk[k].used || c->disk[k].reg || c->disk[k].out); k++)
            ;
        if (k == RDCUNV_MAXNS) break;
        make_one(c, &c->disk[k], &ns, max, model, serial);
        kprintf("nvme: namespace %lu served after the reset: a disk of its own\n", ns.nsid);
        if (k >= c->nd) c->nd = k + 1;
    }
}

void rdcu_nvb_away(struct rdcu_nvc *c, const char *why)
{
    u32 k;

    for (k = 0; k < c->nd; k++) {
        struct rdcu_nvd *n = &c->disk[k];
        if (!n->used) continue;
        if (n->d.present) kprintf("nvme: disk %s (namespace %lu) %s\n", n->d.model, n->nsid, why);
        n->d.present = 0;
        n->out = 1;
    }
}

/* the core's result for the block layer */
static int nb_result(struct rdcu_nvd *n, int rc)
{
    if (rc == RDCUNV_OK) return 0;
    if (rc == RDCUNV_E_WPROT) {
        /* the namespace write-protected (NSATTR, or the status on a write):
           a write-protect error, as a USB stick's, and the next ones refused
           by the block layer before they reach the controller (section 3) */
        n->d.wprot = 1;
        return B_WPROT;
    }
    if (rc == RDCUNV_E_GONE) {
        rdcu_nv_lost(n->c);
        return B_NOTREADY;
    }
    return B_ERR;
}

static int hang_rc(int rc)
{
    return rc == RDCUNV_E_TIMEOUT || rc == RDCUNV_E_FATAL;
}

/* a copy of 64 KB at most, the call's budget looked at at each 4 KB */
static void copy_paced(struct rdcu_nvc *c, void *to, const void *from, u32 bytes)
{
    u32 at, n;
    for (at = 0; at < bytes; at += n) {
        n = bytes - at < 4096 ? bytes - at : 4096;
        c->core->svc->stall(c, 1);
        rdcunv_copy((u8 *)to + at, (const u8 *)from + at, n);
    }
}

static int nb_rw(struct blkdev *d, u64 lba, u32 cnt, void *buf, int write)
{
    struct rdcu_nvd *n = (struct rdcu_nvd *)d->priv;
    struct rdcu_nvc *c = n->c;
    u32 bytes;
    int rc, ok, again = 0;

    if (!d->present) return B_NOTREADY;
    if (cnt == 0 || cnt > d->maxxfer) return B_ERR;
    if (write && d->wprot) return B_WPROT;
    bytes = cnt * d->ssize;
    for (;;) {
        if (!rdcu_nv_own(c)) return B_NOTREADY;
        if (!d->present) {
            rdcu_nv_release(c);
            return B_NOTREADY;
        }
        /* asked once it is the request's: the stack may have marked the drive
           while it was waited for; and a request already told failed gets no
           further command */
        if ((write && rdcu_nvb_is_unsafe(c)) || rdcu_nv_given_up()) {
            if (write) rdcu_nvb_unsafe(c);
            rdcu_nv_release(c);
            return B_ERR;
        }
        if (write) copy_paced(c, c->mem.bounce, buf, bytes);
        c->writing = (u32)(write != 0);
        if (write) n->dirty = 1;
        rc = rdcunv_rw(c->core, n->nsid, lba, cnt, write);
        /* marked before anything is told or waited for: a write not done or
           given up, a command past its time-out or a fatal controller */
        if (hang_rc(rc) || (write && (rc != RDCUNV_OK || rdcu_nv_given_up()))) rdcu_nvb_unsafe(c);
        /* a write is told in flight until its result is taken, a departure
           found by the write itself included (rdcu_nv_lost) */
        if (!hang_rc(rc)) {
            if (rc == RDCUNV_OK && !write) copy_paced(c, buf, c->mem.bounce, bytes);
            rdcu_nv_release(c);
            rc = nb_result(n, rc);
            c->writing = 0;
            /* one given again after a reset is not given a third time by the
               block layer's own retries (section 10) */
            return again && rc == B_ERR ? B_NOTREADY : rc;
        }
        /* section 10: the command given up and the controller reset by its
           stack; a read given once more, a write that was in flight ended
           uncertain (DOS's own retry of it is then served normally) */
        ok = rdcu_nv_hung(c);
        c->writing = 0;
        if (write) return BLK_WRITE_UNCERTAIN;  /* whatever became of the controller */
        if (!ok || !d->present) return B_NOTREADY;
        if (again++) return B_NOTREADY;
    }
}

static int nb_flush(struct blkdev *d)
{
    struct rdcu_nvd *n = (struct rdcu_nvd *)d->priv;
    struct rdcu_nvc *c = n->c;
    int rc, again = 0;

    if (!d->present) return B_NOTREADY;
    for (;;) {
        if (!rdcu_nv_own(c)) return B_ERR;      /* a stop's admission closed, its own flush not confirmed yet */
        rc = rdcunv_flush(c->core, n->nsid);
        if (rc != RDCUNV_OK) rdcu_nvb_unsafe(c);
        else n->dirty = 0;
        /* a flush that works does not clear the mark: made all the same, and
           answered as failed */
        /* B_ERR, not B_NOTREADY, where it was asked and not confirmed: a
           caller counts it as failed (rdcu_api_flush) */
        if (!hang_rc(rc)) {
            rdcu_nv_release(c);
            rc = nb_result(n, rc);
            if (rc == 0 && rdcu_nvb_is_unsafe(c)) return B_ERR;
            return rc == B_NOTREADY ? B_ERR : rc;
        }
        if (!rdcu_nv_hung(c) || !d->present) return B_ERR;
        if (again++) return B_ERR;
    }
}

/* section 3: the controller enabled and not fatal, and the namespace among
   those served as last read; not read while another owner holds it */
static int nb_ready(struct blkdev *d)
{
    struct rdcu_nvd *n = (struct rdcu_nvd *)d->priv;
    struct rdcu_nvc *c = n->c;

    if (!d->present || c->state != RDCU_NV_LIVE || c->closed || c->gone) return 0;
    if (c->owner != RDCU_NV_OWN_NONE) return 1;
    if (!rdcunv_ready(c->core)) {
        if (c->core->Gone) rdcu_nv_lost(c);
        return 0;
    }
    return 1;
}
